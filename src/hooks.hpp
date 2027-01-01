#pragma once

#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <random>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "aob.hpp"
#include "config.hpp"
#include "catalog.hpp"
#include "talk_entry.hpp"
#include "overlay_ui.hpp"
#include "MinHook.h"

namespace mod {

// ============================================================
// Global state & logger
// ============================================================
inline std::mutex g_log_mtx;
inline std::ofstream g_log_file;
inline std::mutex g_cfg_mtx;
inline ModConfig g_cfg;
inline uint64_t g_cfg_rev_counter = 0;
inline FILETIME g_cfg_last_write{};
inline bool g_cfg_has_mtime = false;
inline std::wstring g_dll_dir;
inline std::wstring g_data_dir;
inline std::wstring g_cfg_path;
inline std::wstring g_state_path;
inline std::wstring g_cmd_path;
inline std::wstring g_shared_dir;
inline std::wstring g_shared_state_path;
inline std::wstring g_shared_cmd_path;
inline std::wstring g_active_dir_ptr_path;
inline bool g_has_sibling_toml = false;
inline FILETIME g_active_ptr_mtime{};
inline bool g_active_ptr_has_mtime = false;
inline std::atomic<bool> g_running{true};
inline std::atomic<bool> g_hooks_ready{false};
inline bool g_overlay_has_unsynced_wl = false;
inline std::vector<int32_t> g_overlay_last_buff_ids;
inline std::vector<int32_t> g_overlay_last_tier_pairs;
inline std::vector<int32_t> g_overlay_last_wep_ids;

inline std::string WideToUtf8(const std::wstring& ws) {
    if (ws.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), static_cast<int>(ws.size()), out.data(), len, nullptr, nullptr);
    return out;
}

inline std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

inline std::string JsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '"':  out += "\\\""; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c >= 0x20) out.push_back(static_cast<char>(c));
                break;
        }
    }
    return out;
}

inline bool QueryFileWriteTime(const std::wstring& path, FILETIME& out_ft) {
    if (path.empty()) return false;
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) {
        return false;
    }
    out_ft = fad.ftLastWriteTime;
    return true;
}

inline void WriteTextFileAtomic(const std::wstring& path, const std::string& content) {
    if (path.empty()) return;
    std::wstring tmp_path = path + L".tmp";
    {
        std::ofstream f{std::filesystem::path(tmp_path), std::ios::out | std::ios::trunc};
        if (!f.is_open()) return;
        f << content;
    }
    MoveFileExW(tmp_path.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

inline std::mutex g_param_patch_mtx;

inline void Log(const char* fmt, ...) {
    std::lock_guard<std::mutex> lock(g_log_mtx);
    if (!g_log_file.is_open()) return;

    SYSTEMTIME st;
    GetLocalTime(&st);
    char prefix[32];
    std::snprintf(prefix, sizeof(prefix), "[%02u:%02u:%02u.%03u] ",
                  st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);

    char buf[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    g_log_file << prefix << buf << "\n";
    g_log_file.flush();
}

inline ModConfig GetConfigSnapshot() {
    std::lock_guard<std::mutex> lock(g_cfg_mtx);
    return g_cfg;
}

inline bool QueryConfigWriteTime(FILETIME& out_ft) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(g_cfg_path.c_str(), GetFileExInfoStandard, &fad)) {
        return false;
    }
    out_ft = fad.ftLastWriteTime;
    return true;
}

inline void ReloadConfig(const char* reason = "startup") {
    ModConfig next;
    uint64_t next_rev = g_cfg_rev_counter + 1;
    bool ok = cfg_util::LoadConfig(g_cfg_path, next, next_rev);
    if (ok) {
        g_cfg_rev_counter = next_rev;
        FILETIME ft{};
        if (QueryConfigWriteTime(ft)) {
            g_cfg_last_write = ft;
            g_cfg_has_mtime = true;
        }
        {
            std::lock_guard<std::mutex> lock(g_cfg_mtx);
            g_cfg = next;
        }
        Log("[Config:%s] OK: enabled=%d, base=%.1f, cap=%.1f, exp=%.2f, team_max=%d | dormant=%d (hitMax=%.0f%%, sameNameUp=%d->%d p=%.2f, xpool=%d@%.2f, wl=%zu, pairs=%zu) | weapon=%d (t1->t2=%.2f t3Thr=%.0f t1->t3=%.2f t2->t3=%.2f ext=%d@%.2f, effHitMax=%.0f%% wl=%zu)",
            reason,
            next.enabled ? 1 : 0, next.base_discovery, next.cap_discovery, next.curve_exponent,
            next.team_max_discovery ? 1 : 0,
            next.dormant_enabled ? 1 : 0, next.max_target_hit_chance * 100.0f,
            next.enable_pool_upgrade ? 1 : 0, next.upgrade_target_table_id,
            next.max_blue_to_purple_pool_chance,
            next.cross_pool_whitelist_redirect ? 1 : 0, next.max_cross_pool_redirect_chance,
            next.whitelist_buff_ids.size(),
            next.lower_to_higher_buff.size(),
            next.weapon_enabled ? 1 : 0,
            next.max_tier1_to_tier2_chance, next.tier3_jump_threshold, next.max_tier1_to_tier3_chance, next.max_tier2_to_tier3_chance,
            next.allow_extended_tiers ? 1 : 0, next.max_extended_tier_chance,
            next.max_effect_hit_chance * 100.0f,
            next.whitelist_effect_ids.size());
    } else {
        Log("[Config:%s] Could not open config file; keeping current settings.", reason);
    }
}

// ============================================================
// Resolved game pointers & function typedefs
// ============================================================
using FnCalcItemDiscoveryFloat = float(__fastcall*)(void* player_game_data, void* special_effect);
using FnGetLocalPlayerItemDiscoveryFloat = float(__fastcall*)();
using FnChrSetGetCapacity = uint32_t(__fastcall*)(uintptr_t chr_set);
using FnChrSetGetChrAt = uintptr_t(__fastcall*)(uintptr_t chr_set, uint32_t index);

struct ItemTableRange {
    uint8_t* param_data;
    uint32_t start_idx;
    uint32_t end_idx;
    int32_t table_id;
    uint32_t row_count;
};

using FnItemTableRangeRollIndex = int32_t(__fastcall*)(ItemTableRange* range, uint8_t only_for_class, int32_t weapon_type_discovery, void* ctx);
using FnGenerateCustomWeaponWrapper = void*(__fastcall*)(void* cw_holder, void* out_weapon, uint8_t arg3, uint8_t arg4);

inline FnCalcItemDiscoveryFloat g_fnCalcItemDiscoveryFloat = nullptr;
inline FnGetLocalPlayerItemDiscoveryFloat g_fnGetLocalDiscoveryFloat = nullptr;
inline float* g_debugItemDiscovery = nullptr;
inline uintptr_t* g_worldChrManPtr = nullptr;
inline uintptr_t* g_soloParamRepoPtr = nullptr;
inline uintptr_t* g_gameDataManPtr = nullptr;

inline FnItemTableRangeRollIndex g_origItemTableRoll = nullptr;
inline FnGenerateCustomWeaponWrapper g_origGenCustomWeapon = nullptr;

constexpr uintptr_t OFF_WCM_PLAYER_CHR_SET = 0x9A40;
constexpr uintptr_t OFF_PLAYER_SPECIAL_EFFECT = 0x190;
constexpr uintptr_t OFF_PLAYER_GAME_DATA = 0x5A0;

// ============================================================
// Generic PARAM helpers & SoloParamRepository lookup by type name
// ============================================================
inline const char* GetParamTypeName(const uint8_t* param_data) {
    if (!aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(param_data))) return nullptr;
    uint8_t fmt2d = param_data[0x2D];
    if (fmt2d & 0x80) {
        int64_t tp_off = *reinterpret_cast<const int64_t*>(param_data + 0x10);
        if (tp_off <= 0 || tp_off > 64 * 1024 * 1024) return nullptr;
        return reinterpret_cast<const char*>(param_data + tp_off);
    }
    return reinterpret_cast<const char*>(param_data + 0x0C);
}

inline std::vector<uint8_t*> FindAllParamDataByType(const char* target_type) {
    std::vector<uint8_t*> out;
    if (!g_soloParamRepoPtr || !aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(g_soloParamRepoPtr))) {
        return out;
    }
    uintptr_t repo = *g_soloParamRepoPtr;
    if (!aob::IsValidUserPtr(repo)) return out;

    for (uint32_t i = 0; i < 0xFE; ++i) {
        uintptr_t slot = repo + static_cast<uintptr_t>(i) * 0x48 + 0x80;
        uint32_t cnt = *reinterpret_cast<const uint32_t*>(slot);
        if (cnt == 0 || cnt > 16) continue;
        uintptr_t res_cap = *reinterpret_cast<const uintptr_t*>(slot + 8);
        if (!aob::IsValidUserPtr(res_cap)) continue;
        uintptr_t hdr = *reinterpret_cast<const uintptr_t*>(res_cap + 0x80);
        if (!aob::IsValidUserPtr(hdr)) continue;
        uintptr_t pdata = *reinterpret_cast<const uintptr_t*>(hdr + 0x80);
        if (!aob::IsValidUserPtr(pdata)) continue;

        const char* tp = GetParamTypeName(reinterpret_cast<const uint8_t*>(pdata));
        if (tp && aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(tp))) {
            if (std::strncmp(tp, target_type, 64) == 0) {
                out.push_back(reinterpret_cast<uint8_t*>(pdata));
            }
        }
    }
    return out;
}

inline uint8_t* FindParamDataByType(const char* target_type) {
    auto list = FindAllParamDataByType(target_type);
    return list.empty() ? nullptr : list.front();
}

inline uint8_t* GetAttachEffectTableParamData() {
    static std::atomic<uint8_t*> cached{nullptr};
    uint8_t* p = cached.load(std::memory_order_acquire);
    if (p) return p;
    p = FindParamDataByType("ATTACHEFFECT_TABLE_PARAM_ST");
    if (p) {
        cached.store(p, std::memory_order_release);
        Log("[Param] Resolved ATTACHEFFECT_TABLE_PARAM_ST = 0x%llX", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(p)));
    }
    return p;
}

inline uint8_t* GetPermanentBuffParamData() {
    static std::atomic<uint8_t*> cached{nullptr};
    uint8_t* p = cached.load(std::memory_order_acquire);
    if (p) return p;
    p = FindParamDataByType("PERMANENT_BUFF_PARAM_ST");
    if (p) {
        cached.store(p, std::memory_order_release);
        Log("[Param] Resolved PERMANENT_BUFF_PARAM_ST = 0x%llX", static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(p)));
    }
    return p;
}

inline uint8_t* GetParamRowData(uint8_t* param_data, uint32_t abs_row_idx) {
    if (!aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(param_data))) return nullptr;
    uint16_t total_rows = *reinterpret_cast<const uint16_t*>(param_data + 0x0A);
    if (abs_row_idx >= total_rows) return nullptr;

    uint8_t fmt2d = param_data[0x2D];
    if (fmt2d & 0x04) {
        const uint8_t* hdr = param_data + 0x40 + static_cast<size_t>(abs_row_idx) * 24;
        int64_t data_off = *reinterpret_cast<const int64_t*>(hdr + 8);
        if (data_off <= 0) return nullptr;
        return param_data + data_off;
    } else {
        const uint8_t* hdr = param_data + 0x30 + static_cast<size_t>(abs_row_idx) * 12;
        int32_t data_off = *reinterpret_cast<const int32_t*>(hdr + 4);
        if (data_off <= 0) return nullptr;
        return param_data + data_off;
    }
}

inline int64_t GetParamRowId(const uint8_t* param_data, uint32_t abs_row_idx) {
    uint8_t fmt2d = param_data[0x2D];
    if (fmt2d & 0x04) {
        const uint8_t* hdr = param_data + 0x40 + static_cast<size_t>(abs_row_idx) * 24;
        return *reinterpret_cast<const int64_t*>(hdr);
    } else {
        const uint8_t* hdr = param_data + 0x30 + static_cast<size_t>(abs_row_idx) * 12;
        return static_cast<int64_t>(*reinterpret_cast<const int32_t*>(hdr));
    }
}

inline bool FindTableRangeInParam(const uint8_t* param_data, int32_t target_id, uint32_t& out_start, uint32_t& out_end) {
    if (!aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(param_data))) return false;
    uint32_t total = *reinterpret_cast<const uint16_t*>(param_data + 0x0A);
    if (total == 0) return false;

    uint32_t lo = 0, hi = total;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (GetParamRowId(param_data, mid) < target_id) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    if (lo >= total || GetParamRowId(param_data, lo) != target_id) return false;

    uint32_t end = lo + 1;
    while (end < total && GetParamRowId(param_data, end) == target_id) {
        ++end;
    }
    out_start = lo;
    out_end = end;
    return true;
}

inline bool ParamHasRowId(const uint8_t* param_data, int32_t target_id) {
    uint32_t s = 0, e = 0;
    return FindTableRangeInParam(param_data, target_id, s, e);
}

// ============================================================
// Live Item Discovery Reader & Diminishing-Returns Curve
// ============================================================
struct DiscoverySnapshot {
    float effective = 100.0f;
    float local = 100.0f;
    bool is_override = false;
    float override_value = -1.0f;
    std::vector<float> party_values;
};

inline DiscoverySnapshot ReadDiscoverySnapshot() {
    DiscoverySnapshot snap;

    if (g_debugItemDiscovery && aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(g_debugItemDiscovery))) {
        float dbg = *g_debugItemDiscovery;
        if (dbg >= 0.0f) {
            snap.is_override = true;
            snap.override_value = dbg * 100.0f;
            snap.effective = snap.override_value;
            snap.local = snap.override_value;
            return snap;
        }
    }

    float best = 100.0f;
    bool gdm_ready = false;
    if (g_fnGetLocalDiscoveryFloat && g_gameDataManPtr && aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(g_gameDataManPtr))) {
        uintptr_t gdm = *g_gameDataManPtr;
        if (aob::IsValidUserPtr(gdm)) {
            gdm_ready = true;
            uintptr_t pgd = *reinterpret_cast<uintptr_t*>(gdm + 0x08);
            if (aob::IsValidUserPtr(pgd)) {
                float loc = g_fnGetLocalDiscoveryFloat() * 100.0f;
                if (std::isfinite(loc) && loc >= 0.0f && loc <= 10000.0f) {
                    best = loc;
                    snap.local = loc;
                }
            }
        }
    }

    auto cfg = GetConfigSnapshot();
    if (gdm_ready && g_worldChrManPtr && g_fnCalcItemDiscoveryFloat && aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(g_worldChrManPtr))) {
        uintptr_t wcm = *g_worldChrManPtr;
        if (aob::IsValidUserPtr(wcm)) {
            uintptr_t chr_set = wcm + OFF_WCM_PLAYER_CHR_SET;
            uintptr_t vtable_addr = *reinterpret_cast<uintptr_t*>(chr_set);
            if (aob::IsValidUserPtr(vtable_addr)) {
                auto* vt = reinterpret_cast<uintptr_t*>(vtable_addr);
                if (aob::IsValidUserPtr(vt[0]) && aob::IsValidUserPtr(vt[1])) {
                    auto fnCap = reinterpret_cast<FnChrSetGetCapacity>(vt[0]);
                    auto fnAt = reinterpret_cast<FnChrSetGetChrAt>(vt[1]);
                    uint32_t cap = fnCap(chr_set);
                    if (cap > 0 && cap <= 32) {
                        for (uint32_t i = 0; i < cap; ++i) {
                            uintptr_t player = fnAt(chr_set, i);
                            if (!aob::IsValidUserPtr(player)) continue;
                            uintptr_t pgd = *reinterpret_cast<uintptr_t*>(player + OFF_PLAYER_GAME_DATA);
                            uintptr_t spe = *reinterpret_cast<uintptr_t*>(player + OFF_PLAYER_SPECIAL_EFFECT);
                            if (!aob::IsValidUserPtr(pgd) || !aob::IsValidUserPtr(spe)) continue;
                            float d = g_fnCalcItemDiscoveryFloat(reinterpret_cast<void*>(pgd), reinterpret_cast<void*>(spe)) * 100.0f;
                            if (std::isfinite(d) && d >= 0.0f && d <= 10000.0f) {
                                snap.party_values.push_back(d);
                                if (cfg.team_max_discovery && d > best) best = d;
                            }
                        }
                    }
                }
            }
        }
    }

    snap.effective = best;
    return snap;
}

inline float ReadEffectiveDiscovery(float* out_local = nullptr, int* out_party_count = nullptr, bool* out_is_override = nullptr) {
    DiscoverySnapshot snap = ReadDiscoverySnapshot();
    if (out_local) *out_local = snap.local;
    if (out_party_count) *out_party_count = static_cast<int>(snap.party_values.size());
    if (out_is_override) *out_is_override = snap.is_override;
    return snap.effective;
}

// Diminishing-returns progress curve: t(d) = ((d - base) / (cap - base))^exponent
inline float ComputeProgress(float discovery, const ModConfig& cfg) {
    if (discovery <= cfg.base_discovery) return 0.0f;
    float denom = cfg.cap_discovery - cfg.base_discovery;
    if (denom <= 0.0f) return 1.0f;
    float u = std::clamp((discovery - cfg.base_discovery) / denom, 0.0f, 1.0f);
    if (u <= 0.0f) return 0.0f;
    if (u >= 1.0f) return 1.0f;
    float exp_val = std::clamp(cfg.curve_exponent, 0.10f, 3.0f);
    return std::clamp(std::pow(u, exp_val), 0.0f, 1.0f);
}

inline float RandomUnitFloat() {
    thread_local std::mt19937 rng([] {
        LARGE_INTEGER li;
        QueryPerformanceCounter(&li);
        std::random_device rd;
        return static_cast<uint32_t>(rd() ^ li.LowPart ^ GetCurrentThreadId());
    }());
    thread_local std::uniform_real_distribution<float> dist(0.0f, 1.0f);
    return dist(rng);
}

// ============================================================
// Exact Target-Hit-Rate Weight Solver (Pool-Size Independent)
// ============================================================
struct WeightSlot {
    bool is_s16 = false;
    uint16_t* ptr_u16 = nullptr;
    int16_t* ptr_s16 = nullptr;
    uint16_t orig_u16 = 0;
    int16_t orig_s16 = 0;

    uint32_t orig_val() const {
        return is_s16 ? static_cast<uint32_t>(orig_s16) : static_cast<uint32_t>(orig_u16);
    }
    uint32_t max_cap() const {
        return is_s16 ? 32767u : 65535u;
    }
    void write(uint32_t v) const {
        uint32_t c = std::min(v, max_cap());
        if (is_s16) *ptr_s16 = static_cast<int16_t>(c);
        else *ptr_u16 = static_cast<uint16_t>(c);
    }
    void restore() const {
        if (is_s16) *ptr_s16 = orig_s16;
        else *ptr_u16 = orig_u16;
    }
};

// Adjusts wl_slots & other_slots in place so total whitelist probability == target_p.
// Returns the applied target probability (0..1) and populates patched_out for later restore.
inline float ApplyTargetHitRate(
    const std::vector<WeightSlot>& wl_slots,
    const std::vector<WeightSlot>& other_slots,
    float progress_t,
    float max_hit_chance,
    bool allow_zero_other,
    std::vector<WeightSlot>& patched_out,
    bool* out_zeroed_other = nullptr)
{
    if (out_zeroed_other) *out_zeroed_other = false;
    if (wl_slots.empty()) return 0.0f;
    if (other_slots.empty()) return 1.0f;

    double w_wl = 0.0, w_other = 0.0;
    uint32_t max_wl_orig = 1;
    uint32_t min_wl_cap = 65535u;
    for (const auto& s : wl_slots) {
        uint32_t v = s.orig_val();
        w_wl += static_cast<double>(v);
        if (v > max_wl_orig) max_wl_orig = v;
        if (s.max_cap() < min_wl_cap) min_wl_cap = s.max_cap();
    }
    for (const auto& s : other_slots) {
        w_other += static_cast<double>(s.orig_val());
    }
    if (w_wl <= 0.0) return 0.0f;

    double p0 = w_wl / (w_wl + w_other);
    double p_max = std::clamp(static_cast<double>(max_hit_chance), 0.0, 1.0);
    if (progress_t <= 0.0f || p_max <= p0) {
        return static_cast<float>(p0);
    }

    double p_target = std::clamp(p0 + static_cast<double>(progress_t) * (p_max - p0), p0, 1.0);

    // Exact 100% mode when at cap with max_hit_chance == 1.0
    if (p_target >= 0.9999) {
        if (allow_zero_other) {
            for (const auto& s : other_slots) {
                patched_out.push_back(s);
                s.write(0);
            }
            if (out_zeroed_other) *out_zeroed_other = true;
            return 1.0f;
        } else {
            // Safe near-100% (~99.9%) mode when caller needs non-zero fallback rows (e.g. multi-slot weapon exclusivity)
            double scale_wl = static_cast<double>(min_wl_cap) / static_cast<double>(max_wl_orig);
            double new_w_wl = 0.0;
            for (const auto& s : wl_slots) {
                uint32_t nw = std::max<uint32_t>(1u, static_cast<uint32_t>(std::lround(static_cast<double>(s.orig_val()) * scale_wl)));
                patched_out.push_back(s);
                s.write(nw);
                new_w_wl += std::min(nw, s.max_cap());
            }
            double new_w_other = 0.0;
            for (const auto& s : other_slots) {
                patched_out.push_back(s);
                s.write(1u);
                new_w_other += 1.0;
            }
            return static_cast<float>(new_w_wl / (new_w_wl + new_w_other));
        }
    }

    // Intermediate target hit rate: exact solver M = (p/(1-p)) * (W_other / W_wl)
    double mult = (p_target / (1.0 - p_target)) * (w_other / w_wl);
    if (mult <= 1.0001) return static_cast<float>(p0);

    double max_safe_mult = static_cast<double>(min_wl_cap) / static_cast<double>(max_wl_orig);
    double wl_scale = std::min(mult, max_safe_mult);
    double other_scale = (mult > max_safe_mult) ? (max_safe_mult / mult) : 1.0;

    double eff_w_wl = 0.0;
    for (const auto& s : wl_slots) {
        uint32_t nw = std::max<uint32_t>(1u, static_cast<uint32_t>(std::lround(static_cast<double>(s.orig_val()) * wl_scale)));
        nw = std::min(nw, s.max_cap());
        if (nw != s.orig_val()) {
            patched_out.push_back(s);
            s.write(nw);
        }
        eff_w_wl += static_cast<double>(nw);
    }

    double eff_w_other = 0.0;
    if (other_scale < 0.9999) {
        for (const auto& s : other_slots) {
            uint32_t nw = std::max<uint32_t>(1u, static_cast<uint32_t>(std::lround(static_cast<double>(s.orig_val()) * other_scale)));
            if (nw != s.orig_val()) {
                patched_out.push_back(s);
                s.write(nw);
            }
            eff_w_other += static_cast<double>(nw);
        }
    } else {
        eff_w_other = w_other;
    }

    return static_cast<float>(eff_w_wl / (eff_w_wl + eff_w_other));
}

// ============================================================
// Generic Dormant Power pool discovery cache (zero mod hardcoding)
// ============================================================
struct BuffPoolRangeCache {
    int32_t table_id;
    uint32_t start_idx;
    uint32_t end_idx;
    uint32_t matched_wl_rows;
};

inline std::mutex g_buff_cache_mtx;
inline uint64_t g_buff_cache_rev = UINT64_MAX;
inline uint8_t* g_buff_cache_param = nullptr;
inline std::vector<BuffPoolRangeCache> g_wl_buff_pools;

inline bool IsBuffPoolTable(uint8_t* it_param, uint32_t start_idx, uint32_t end_idx, const uint8_t* pb_param) {
    if (end_idx <= start_idx) return false;
    uint32_t count = end_idx - start_idx;
    if (count < 2 || count > 1024) return false;

    uint32_t active_rows = 0;
    uint32_t buff_rows = 0;
    for (uint32_t i = start_idx; i < end_idx; ++i) {
        uint8_t* row = GetParamRowData(it_param, i);
        if (!row) continue;
        int32_t cat = *reinterpret_cast<const int32_t*>(row + 0x04);
        int32_t item_id = *reinterpret_cast<const int32_t*>(row + 0x08);
        uint16_t w = *reinterpret_cast<const uint16_t*>(row + 0x0C);
        if (w == 0) continue;
        ++active_rows;
        if (cat == 1) {
            if (pb_param) {
                if (ParamHasRowId(pb_param, item_id)) ++buff_rows;
            } else if (item_id >= 8000000) {
                ++buff_rows;
            }
        }
    }
    return active_rows >= 2 && buff_rows * 2 >= active_rows;
}

inline void RefreshWhitelistBuffPoolCache(uint8_t* it_param, const ModConfig& cfg) {
    std::lock_guard<std::mutex> lock(g_buff_cache_mtx);
    if (g_buff_cache_rev == cfg.revision && g_buff_cache_param == it_param) return;

    g_wl_buff_pools.clear();
    g_buff_cache_rev = cfg.revision;
    g_buff_cache_param = it_param;

    if (cfg.whitelist_buff_ids.empty() || !aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(it_param))) {
        return;
    }

    const uint8_t* pb_param = GetPermanentBuffParamData();
    uint32_t total = *reinterpret_cast<const uint16_t*>(it_param + 0x0A);

    uint32_t idx = 0;
    while (idx < total) {
        int64_t tid64 = GetParamRowId(it_param, idx);
        uint32_t end = idx + 1;
        while (end < total && GetParamRowId(it_param, end) == tid64) {
            ++end;
        }
        int32_t tid = static_cast<int32_t>(tid64);
        if (tid != 4200000 && IsBuffPoolTable(it_param, idx, end, pb_param)) {
            uint32_t wl_hits = 0;
            for (uint32_t r = idx; r < end; ++r) {
                uint8_t* row = GetParamRowData(it_param, r);
                if (!row) continue;
                int32_t cat = *reinterpret_cast<const int32_t*>(row + 0x04);
                int32_t iid = *reinterpret_cast<const int32_t*>(row + 0x08);
                uint16_t w = *reinterpret_cast<const uint16_t*>(row + 0x0C);
                if (cat == 1 && w > 0 && cfg.whitelist_buff_ids.find(iid) != cfg.whitelist_buff_ids.end()) {
                    ++wl_hits;
                }
            }
            if (wl_hits > 0) {
                g_wl_buff_pools.push_back({tid, idx, end, wl_hits});
            }
        }
        idx = end;
    }

    Log("[SystemA:Cache] Discovered %zu active buff pools containing whitelisted IDs.", g_wl_buff_pools.size());
}

inline bool FindBuffInTable(uint8_t* param_data, uint32_t start_idx, uint32_t end_idx, int32_t target_buff_id, int32_t& out_rel_idx) {
    if (!aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(param_data)) || end_idx <= start_idx) return false;
    for (uint32_t i = start_idx; i < end_idx; ++i) {
        uint8_t* row = GetParamRowData(param_data, i);
        if (!row) continue;
        int32_t cat = *reinterpret_cast<const int32_t*>(row + 0x04);
        int32_t iid = *reinterpret_cast<const int32_t*>(row + 0x08);
        uint16_t w = *reinterpret_cast<const uint16_t*>(row + 0x0C);
        if (cat == 1 && w > 0 && iid == target_buff_id) {
            out_rel_idx = static_cast<int32_t>(i - start_idx);
            return true;
        }
    }
    return false;
}

inline bool LocateHigherBuffEntry(
    uint8_t* it_param,
    int32_t preferred_table_id,
    int32_t target_buff_id,
    int32_t& out_table_id,
    uint32_t& out_start,
    uint32_t& out_end,
    int32_t& out_rel_idx)
{
    // 1. Check preferred target table (e.g. 4200300) first
    if (preferred_table_id > 0) {
        uint32_t s = 0, e = 0;
        if (FindTableRangeInParam(it_param, preferred_table_id, s, e)) {
            int32_t rel = -1;
            if (FindBuffInTable(it_param, s, e, target_buff_id, rel)) {
                out_table_id = preferred_table_id;
                out_start = s;
                out_end = e;
                out_rel_idx = rel;
                return true;
            }
        }
    }

    // 2. Fallback: scan active buff tables in PARAM (excluding 4200000 master list)
    const uint8_t* pb_param = GetPermanentBuffParamData();
    uint32_t total = *reinterpret_cast<const uint16_t*>(it_param + 0x0A);
    uint32_t idx = 0;
    while (idx < total) {
        int64_t tid64 = GetParamRowId(it_param, idx);
        uint32_t end = idx + 1;
        while (end < total && GetParamRowId(it_param, end) == tid64) {
            ++end;
        }
        int32_t tid = static_cast<int32_t>(tid64);
        if (tid != 4200000 && tid != preferred_table_id && IsBuffPoolTable(it_param, idx, end, pb_param)) {
            int32_t rel = -1;
            if (FindBuffInTable(it_param, idx, end, target_buff_id, rel)) {
                out_table_id = tid;
                out_start = idx;
                out_end = end;
                out_rel_idx = rel;
                return true;
            }
        }
        idx = end;
    }
    return false;
}

// ============================================================
// Hook 1: System A - Same-Name Tier Upgrade & Exact Hit-Rate
// ============================================================
struct OrbBatchState {
    void* ctx = nullptr;
    uint64_t last_tick_ms = 0;
    std::unordered_set<int32_t> rolled_buff_ids;
};

inline int32_t __fastcall Hook_ItemTableRange_RollIndex(
    ItemTableRange* range,
    uint8_t only_for_class,
    int32_t weapon_type_discovery,
    void* ctx)
{
    auto cfg = GetConfigSnapshot();
    if (!cfg.enabled || !cfg.dormant_enabled || !range || !aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(range->param_data))) {
        return g_origItemTableRoll(range, only_for_class, weapon_type_discovery, ctx);
    }

    int32_t orig_table_id = range->table_id;
    const uint8_t* pb_param = GetPermanentBuffParamData();
    bool is_buff_pool = (orig_table_id >= 4200000 && orig_table_id <= 4200399) ||
                        IsBuffPoolTable(range->param_data, range->start_idx, range->end_idx, pb_param);

    thread_local OrbBatchState s_orb;
    if (is_buff_pool) {
        uint64_t now_ms = GetTickCount64();
        if (s_orb.ctx != ctx || (now_ms - s_orb.last_tick_ms) > 60ULL) {
            s_orb.ctx = ctx;
            s_orb.rolled_buff_ids.clear();
        }
        s_orb.last_tick_ms = now_ms;
    }

    bool buff_tier_upgraded = false;
    bool pool_redirected = false;
    int32_t upgraded_from_id = -1;

    float discovery = 100.0f;
    bool discovery_read = false;
    auto ensure_discovery = [&]() -> float {
        if (!discovery_read) {
            discovery = ReadEffectiveDiscovery();
            discovery_read = true;
        }
        return discovery;
    };

    auto split_pool_slots = [&](std::vector<WeightSlot>& wl_slots,
                                std::vector<WeightSlot>& other_slots,
                                std::vector<WeightSlot>& suppressed_slots) {
        wl_slots.clear();
        other_slots.clear();
        suppressed_slots.clear();
        uint32_t cnt = range->row_count;
        if (cnt == 0 || cnt > 1024) return;

        std::unordered_set<int32_t> pool_buff_ids;
        if (is_buff_pool && !cfg.lower_to_higher_buff.empty()) {
            for (uint32_t i = 0; i < cnt; ++i) {
                uint8_t* row = GetParamRowData(range->param_data, range->start_idx + i);
                if (!row) continue;
                int32_t cat = *reinterpret_cast<const int32_t*>(row + 0x04);
                int32_t item_id = *reinterpret_cast<const int32_t*>(row + 0x08);
                uint16_t w = *reinterpret_cast<const uint16_t*>(row + 0x0C);
                if (cat == 1 && w > 0) pool_buff_ids.insert(item_id);
            }
        }

        for (uint32_t i = 0; i < cnt; ++i) {
            uint8_t* row = GetParamRowData(range->param_data, range->start_idx + i);
            if (!row) continue;
            int32_t cat = *reinterpret_cast<const int32_t*>(row + 0x04);
            int32_t item_id = *reinterpret_cast<const int32_t*>(row + 0x08);
            auto* w_ptr = reinterpret_cast<uint16_t*>(row + 0x0C);
            uint16_t w = *w_ptr;
            if (w == 0) continue;
            WeightSlot slot;
            slot.is_s16 = false;
            slot.ptr_u16 = w_ptr;
            slot.orig_u16 = w;

            // Suppress dominated lower-value buff if its higher-value sibling exists in the
            // same pool or was already rolled in this 3-choice orb.
            if (is_buff_pool && cat == 1 && !cfg.lower_to_higher_buff.empty()) {
                auto it_hi = cfg.lower_to_higher_buff.find(item_id);
                if (it_hi != cfg.lower_to_higher_buff.end()) {
                    int32_t hi_id = it_hi->second;
                    if (pool_buff_ids.count(hi_id) > 0 || s_orb.rolled_buff_ids.count(hi_id) > 0) {
                        suppressed_slots.push_back(slot);
                        continue;
                    }
                }
            }

            if (!cfg.whitelist_buff_ids.empty() && cat == 1 &&
                cfg.whitelist_buff_ids.find(item_id) != cfg.whitelist_buff_ids.end()) {
                wl_slots.push_back(slot);
            } else {
                other_slots.push_back(slot);
            }
        }
    };

    std::vector<WeightSlot> wl_slots, other_slots, suppressed_slots;
    split_pool_slots(wl_slots, other_slots, suppressed_slots);

    // Step 1: Generic cross-pool redirect if current buff pool contains NONE of the user's selected buffs
    if (is_buff_pool && wl_slots.empty() && cfg.cross_pool_whitelist_redirect && !cfg.whitelist_buff_ids.empty()) {
        float d = ensure_discovery();
        float t = ComputeProgress(d, cfg);
        float chance = std::clamp(t * cfg.max_cross_pool_redirect_chance, 0.0f, 1.0f);
        if (chance > 0.0f && RandomUnitFloat() < chance) {
            RefreshWhitelistBuffPoolCache(range->param_data, cfg);
            std::lock_guard<std::mutex> lock(g_buff_cache_mtx);
            if (!g_wl_buff_pools.empty()) {
                uint32_t total_hits = 0;
                for (const auto& p : g_wl_buff_pools) total_hits += p.matched_wl_rows;
                uint32_t pick = static_cast<uint32_t>(RandomUnitFloat() * static_cast<float>(total_hits));
                if (pick >= total_hits) pick = total_hits - 1;
                const BuffPoolRangeCache* chosen = &g_wl_buff_pools.front();
                uint32_t acc = 0;
                for (const auto& p : g_wl_buff_pools) {
                    acc += p.matched_wl_rows;
                    if (pick < acc) {
                        chosen = &p;
                        break;
                    }
                }
                range->start_idx = chosen->start_idx;
                range->end_idx = chosen->end_idx;
                range->table_id = chosen->table_id;
                range->row_count = chosen->end_idx - chosen->start_idx;
                pool_redirected = true;
            }
            if (pool_redirected) {
                split_pool_slots(wl_slots, other_slots, suppressed_slots);
            }
        }
    }

    // Step 2: Suppress dominated lower-value siblings + exact target-hit-rate weighting
    std::vector<WeightSlot> patched;
    float applied_hit_p = 0.0f;
    bool zeroed_other = false;
    bool fallback_reroll = false;
    int32_t rolled_idx = -1;

    {
        std::lock_guard<std::mutex> param_lock(g_param_patch_mtx);
        for (const auto& s : suppressed_slots) s.write(0);

        if (!wl_slots.empty()) {
            float d = ensure_discovery();
            float t = ComputeProgress(d, cfg);
            applied_hit_p = ApplyTargetHitRate(
                wl_slots, other_slots, t, cfg.max_target_hit_chance,
                true, patched, &zeroed_other);
        }

        rolled_idx = g_origItemTableRoll(range, only_for_class, weapon_type_discovery, ctx);

        for (const auto& s : patched) s.restore();

        // Stage-1 fallback: restore non-whitelisted rows while keeping dominated low-value siblings suppressed
        if (rolled_idx < 0 && zeroed_other) {
            fallback_reroll = true;
            rolled_idx = g_origItemTableRoll(range, only_for_class, weapon_type_discovery, ctx);
        }

        for (const auto& s : suppressed_slots) s.restore();

        // Stage-2 fallback: if suppressing lower-value siblings left nothing rollable, reroll fully vanilla
        if (rolled_idx < 0 && !suppressed_slots.empty()) {
            fallback_reroll = true;
            rolled_idx = g_origItemTableRoll(range, only_for_class, weapon_type_discovery, ctx);
        }
    }

    int32_t rolled_item_id = -1;
    int32_t rolled_cat = -1;
    uint32_t count = range->row_count;
    if (rolled_idx >= 0 && static_cast<uint32_t>(rolled_idx) < count) {
        if (uint8_t* rrow = GetParamRowData(range->param_data, range->start_idx + static_cast<uint32_t>(rolled_idx))) {
            rolled_cat = *reinterpret_cast<const int32_t*>(rrow + 0x04);
            rolled_item_id = *reinterpret_cast<const int32_t*>(rrow + 0x08);
        }
    }

    // Step 3: Post-roll upgrade ONLY for same-name multi-tier buffs (low_id -> high_id).
    // Unique single-tier buffs are left untouched in their original pool.
    if (is_buff_pool && cfg.enable_pool_upgrade && rolled_cat == 1 && rolled_item_id > 0 && !cfg.lower_to_higher_buff.empty()) {
        auto it_hi = cfg.lower_to_higher_buff.find(rolled_item_id);
        if (it_hi != cfg.lower_to_higher_buff.end()) {
            int32_t hi_id = it_hi->second;
            if (s_orb.rolled_buff_ids.count(hi_id) == 0) {
                float d = ensure_discovery();
                float t = ComputeProgress(d, cfg);
                float chance = std::clamp(t * cfg.max_blue_to_purple_pool_chance, 0.0f, 1.0f);
                if (chance > 0.0f && RandomUnitFloat() < chance) {
                    int32_t hi_rel = -1;
                    if (FindBuffInTable(range->param_data, range->start_idx, range->end_idx, hi_id, hi_rel)) {
                        upgraded_from_id = rolled_item_id;
                        rolled_idx = hi_rel;
                        rolled_item_id = hi_id;
                        buff_tier_upgraded = true;
                    } else {
                        int32_t hi_tid = 0;
                        uint32_t hi_s = 0, hi_e = 0;
                        if (LocateHigherBuffEntry(range->param_data, cfg.upgrade_target_table_id, hi_id, hi_tid, hi_s, hi_e, hi_rel)) {
                            range->start_idx = hi_s;
                            range->end_idx = hi_e;
                            range->table_id = hi_tid;
                            range->row_count = hi_e - hi_s;
                            count = range->row_count;
                            upgraded_from_id = rolled_item_id;
                            rolled_idx = hi_rel;
                            rolled_item_id = hi_id;
                            buff_tier_upgraded = true;
                        }
                    }
                }
            }
        }
    }

    if (is_buff_pool && rolled_cat == 1 && rolled_item_id > 0) {
        s_orb.rolled_buff_ids.insert(rolled_item_id);
    }

    if (cfg.debug_enabled && cfg.verbose_log && (buff_tier_upgraded || pool_redirected || !patched.empty() || !suppressed_slots.empty() || is_buff_pool)) {
        float d = ensure_discovery();
        bool hit_wl = (rolled_item_id > 0 && cfg.whitelist_buff_ids.find(rolled_item_id) != cfg.whitelist_buff_ids.end());
        const char* fb_tag = fallback_reroll ? " [FALLBACK:owned]" : "";
        if (buff_tier_upgraded) {
            Log("[SystemA:ItemTable] BUFF UPGRADED %d->%d (tbl %d->%d) rows=%u disc=%.1f hitP=%.1f%% wlRows=%zu sup=%zu -> idx=%d cat=%d itemId=%d %s%s",
                upgraded_from_id, rolled_item_id, orig_table_id, range->table_id, count, d, applied_hit_p * 100.0f,
                wl_slots.size(), suppressed_slots.size(), rolled_idx, rolled_cat, rolled_item_id,
                hit_wl ? "[WHITELIST HIT!]" : "", fb_tag);
        } else if (pool_redirected) {
            Log("[SystemA:ItemTable] POOL REDIRECTED %d->%d rows=%u disc=%.1f hitP=%.1f%% wlRows=%zu sup=%zu -> idx=%d cat=%d itemId=%d %s%s",
                orig_table_id, range->table_id, count, d, applied_hit_p * 100.0f, wl_slots.size(), suppressed_slots.size(),
                rolled_idx, rolled_cat, rolled_item_id, hit_wl ? "[WHITELIST HIT!]" : "", fb_tag);
        } else {
            Log("[SystemA:ItemTable] table=%d rows=%u disc=%.1f hitP=%.1f%% wlRows=%zu sup=%zu -> idx=%d cat=%d itemId=%d %s%s",
                range->table_id, count, d, applied_hit_p * 100.0f, wl_slots.size(), suppressed_slots.size(),
                rolled_idx, rolled_cat, rolled_item_id, hit_wl ? "[WHITELIST HIT!]" : "", fb_tag);
        }
    }

    return rolled_idx;
}

// ============================================================
// Hook 2: System B - Dynamic Weapon Passive Tier Upgrade & Exact Hit-Rate
// ============================================================
inline bool IsStandardOrDeepWeaponPassiveTable(int32_t tid, int32_t& out_base, int32_t& out_tier) {
    int32_t family = tid / 1000000;
    if (family != 501 && family != 505) return false;
    int32_t rem = tid % 1000000;
    int32_t wep_cls = rem / 100000;
    int32_t sub = rem % 100000;
    if (wep_cls < 0 || wep_cls > 6) return false;
    if ((sub % 100) != 0 || sub < 0 || sub > 900) return false;
    out_base = tid - sub;
    out_tier = sub / 100;
    return true;
}

inline bool IsCurseEffectTable(int32_t tid) {
    return tid == 610000000 || tid == 620000000 || tid == 630000000;
}

inline int32_t ProbeMaxTierInMemory(const uint8_t* aet_param, int32_t base_id, int32_t cur_tier) {
    if (!aet_param) {
        return std::max<int32_t>(cur_tier, 2);
    }
    int32_t best = cur_tier;
    for (int32_t tier = cur_tier + 1; tier <= 9; ++tier) {
        if (ParamHasRowId(aet_param, base_id + tier * 100)) {
            best = tier;
        } else {
            break;
        }
    }
    return best;
}

inline int32_t ComputeUpgradedWeaponPassiveTable(int32_t tid, float discovery, float t, const ModConfig& cfg, const uint8_t* aet_param) {
    if (!cfg.allow_cross_rarity || t <= 0.0f) return tid;

    int32_t base_id = 0, cur_tier = 0;
    if (!IsStandardOrDeepWeaponPassiveTable(tid, base_id, cur_tier)) return tid;

    int32_t max_tier = ProbeMaxTierInMemory(aet_param, base_id, cur_tier);
    if (max_tier <= cur_tier) return tid;

    int32_t target_tier = cur_tier;

    if (cur_tier == 0 && max_tier >= 2) {
        float p3 = 0.0f;
        if (discovery > cfg.tier3_jump_threshold) {
            if (cfg.cap_discovery > cfg.tier3_jump_threshold) {
                float u3 = std::clamp(
                    (discovery - cfg.tier3_jump_threshold) / (cfg.cap_discovery - cfg.tier3_jump_threshold),
                    0.0f, 1.0f);
                p3 = std::clamp(u3 * cfg.max_tier1_to_tier3_chance, 0.0f, 1.0f);
            } else {
                p3 = std::clamp(cfg.max_tier1_to_tier3_chance, 0.0f, 1.0f);
            }
        }
        float p2 = std::clamp(t * cfg.max_tier1_to_tier2_chance, 0.0f, 1.0f - p3);
        float u = RandomUnitFloat();
        if (u < p3) target_tier = 2;
        else if (u < p3 + p2) target_tier = 1;
    } else if (cur_tier == 1 && max_tier >= 2) {
        float p3 = std::clamp(t * cfg.max_tier2_to_tier3_chance, 0.0f, 1.0f);
        if (RandomUnitFloat() < p3) target_tier = 2;
    }

    if (cfg.allow_extended_tiers && max_tier > 2 && target_tier >= 2 && target_tier < max_tier) {
        float p_ext = std::clamp(t * cfg.max_extended_tier_chance, 0.0f, 1.0f);
        if (RandomUnitFloat() < p_ext) {
            target_tier = max_tier;
        }
    }

    return base_id + target_tier * 100;
}

inline void* __fastcall Hook_GenerateCustomWeapon_Wrapper(
    void* cw_holder,
    void* out_weapon,
    uint8_t arg3,
    uint8_t arg4)
{
    auto cfg = GetConfigSnapshot();
    if (!cfg.enabled || !cfg.weapon_enabled || !aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(cw_holder))) {
        return g_origGenCustomWeapon(cw_holder, out_weapon, arg3, arg4);
    }

    uint8_t* cw = *reinterpret_cast<uint8_t**>(reinterpret_cast<uintptr_t>(cw_holder) + 0x08);
    if (!aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(cw))) {
        return g_origGenCustomWeapon(cw_holder, out_weapon, arg3, arg4);
    }

    static constexpr size_t SLOT_OFFS[6] = {0x0C, 0x10, 0x14, 0x24, 0x28, 0x2C};
    int32_t orig_ids[6];
    int32_t new_ids[6];
    bool any_valid_slot = false;
    bool any_upgradeable = false;

    for (int i = 0; i < 6; ++i) {
        int32_t tid = *reinterpret_cast<int32_t*>(cw + SLOT_OFFS[i]);
        orig_ids[i] = tid;
        new_ids[i] = tid;
        if (tid > 0 && !IsCurseEffectTable(tid)) {
            any_valid_slot = true;
            int32_t b = 0, tr = 0;
            if (IsStandardOrDeepWeaponPassiveTable(tid, b, tr)) {
                any_upgradeable = true;
            }
        }
    }

    if (!any_valid_slot) {
        return g_origGenCustomWeapon(cw_holder, out_weapon, arg3, arg4);
    }

    uint8_t* aet_param = GetAttachEffectTableParamData();
    float discovery = ReadEffectiveDiscovery();
    float t = ComputeProgress(discovery, cfg);

    bool any_tier_changed = false;
    if (any_upgradeable && t > 0.0f) {
        for (int i = 0; i < 6; ++i) {
            int32_t up = ComputeUpgradedWeaponPassiveTable(orig_ids[i], discovery, t, cfg, aet_param);
            if (up != orig_ids[i]) {
                new_ids[i] = up;
                any_tier_changed = true;
            }
        }
    }

    bool do_eff_weight = cfg.enable_effect_weighting && !cfg.whitelist_effect_ids.empty() && aet_param && t > 0.0f;
    std::vector<WeightSlot> patched_aet;
    size_t total_wl_rows = 0;
    float last_eff_hit_p = 0.0f;
    void* ret = nullptr;

    {
        std::lock_guard<std::mutex> param_lock(g_param_patch_mtx);

        if (any_tier_changed) {
            for (int i = 0; i < 6; ++i) {
                if (new_ids[i] != orig_ids[i]) {
                    *reinterpret_cast<int32_t*>(cw + SLOT_OFFS[i]) = new_ids[i];
                }
            }
        }

        if (do_eff_weight) {
            int32_t unique_tids[6];
            int unique_n = 0;
            for (int i = 0; i < 6; ++i) {
                int32_t tid = new_ids[i];
                if (tid <= 0 || IsCurseEffectTable(tid)) continue;
                bool dup = false;
                for (int j = 0; j < unique_n; ++j) {
                    if (unique_tids[j] == tid) { dup = true; break; }
                }
                if (!dup) unique_tids[unique_n++] = tid;
            }

            std::vector<WeightSlot> wl_slots, other_slots;
            for (int u = 0; u < unique_n; ++u) {
                uint32_t s = 0, e = 0;
                if (!FindTableRangeInParam(aet_param, unique_tids[u], s, e)) continue;
                if (e - s <= 1 || e - s > 2048) continue;

                wl_slots.clear();
                other_slots.clear();

                for (uint32_t r = s; r < e; ++r) {
                    uint8_t* row = GetParamRowData(aet_param, r);
                    if (!row) continue;
                    int32_t ae_id = *reinterpret_cast<const int32_t*>(row + 0x04);
                    auto* w_u16 = reinterpret_cast<uint16_t*>(row + 0x08);
                    auto* w_dlc = reinterpret_cast<int16_t*>(row + 0x0A);
                    int16_t cur_dlc = *w_dlc;

                    WeightSlot slot;
                    if (cur_dlc > 0) {
                        slot.is_s16 = true;
                        slot.ptr_s16 = w_dlc;
                        slot.orig_s16 = cur_dlc;
                    } else if (cur_dlc < 0 && *w_u16 > 0) {
                        slot.is_s16 = false;
                        slot.ptr_u16 = w_u16;
                        slot.orig_u16 = *w_u16;
                    } else {
                        continue; // disabled row (weight == 0)
                    }

                    if (cfg.whitelist_effect_ids.find(ae_id) != cfg.whitelist_effect_ids.end()) {
                        wl_slots.push_back(slot);
                    } else {
                        other_slots.push_back(slot);
                    }
                }

                if (!wl_slots.empty()) {
                    total_wl_rows += wl_slots.size();
                    // Allow strict 0-weight non-whitelist when >= 3 distinct whitelisted rows exist
                    // (otherwise use safe ~99.9% mode so multi-slot weapons never fail exclusivity checks)
                    bool allow_zero = (wl_slots.size() >= 3);
                    last_eff_hit_p = ApplyTargetHitRate(
                        wl_slots, other_slots, t, cfg.max_effect_hit_chance,
                        allow_zero, patched_aet);
                }
            }
        }

        ret = g_origGenCustomWeapon(cw_holder, out_weapon, arg3, arg4);

        for (const auto& s : patched_aet) s.restore();
        if (any_tier_changed) {
            for (int i = 0; i < 6; ++i) {
                if (new_ids[i] != orig_ids[i]) {
                    *reinterpret_cast<int32_t*>(cw + SLOT_OFFS[i]) = orig_ids[i];
                }
            }
        }
    }

    if (cfg.debug_enabled && cfg.verbose_log && (any_tier_changed || total_wl_rows > 0 || any_upgradeable)) {
        int32_t target_wep = *reinterpret_cast<const int32_t*>(cw + 0x04);
        if (any_tier_changed || total_wl_rows > 0) {
            std::string detail;
            for (int i = 0; i < 6; ++i) {
                if (orig_ids[i] != new_ids[i]) {
                    char sb[64];
                    std::snprintf(sb, sizeof(sb), "s%d:%d->%d ", i + 1, orig_ids[i], new_ids[i]);
                    detail += sb;
                }
            }
            Log("[SystemB:WeaponPassive] wepId=%d disc=%.1f tierUp=[%s] effHitP=%.1f%% wlRows=%zu",
                target_wep, discovery, detail.c_str(), last_eff_hit_p * 100.0f, total_wl_rows);
        } else {
            Log("[SystemB:WeaponPassive] wepId=%d disc=%.1f (unchanged: s1=%d s2=%d)",
                target_wep, discovery, orig_ids[0], orig_ids[1]);
        }
    }

    return ret;
}

// ============================================================
// Initialization, Live Telemetry & Background Command Loop
// ============================================================
inline bool InitHooks() {
    uintptr_t addr_it_roll = 0;
    uintptr_t addr_gen_cw = 0;
    uintptr_t addr_calc_disc = 0;
    uintptr_t addr_get_local = 0;
    uintptr_t addr_wcm_pattern = 0;
    uintptr_t addr_solo_param_pattern = 0;

    for (int attempt = 0; attempt < 20; ++attempt) {
        if (!addr_it_roll)
            addr_it_roll = aob::ScanText("48 89 5C 24 20 44 89 44 24 18 88 54 24 10 55 56 57 41 54 41 55 41 56 41 57");
        if (!addr_gen_cw)
            addr_gen_cw = aob::ScanText("48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20 41 56 48 83 EC 30 48 83 3D ?? ?? ?? ?? 00 41 0F B6 F9");
        if (!addr_calc_disc)
            addr_calc_disc = aob::ScanText("48 89 5C 24 08 57 48 83 EC 60 F3 0F 10 05 ?? ?? ?? ?? 48 8B DA 0F 29 7C 24 40 48 8B F9 0F 57 FF 0F 2F C7");
        if (!addr_get_local)
            addr_get_local = aob::ScanText("40 53 48 83 EC 20 48 8B 05 ?? ?? ?? ?? 48 8B 58 08 48 85 DB 74 18 48 8B CB E8 ?? ?? ?? ?? 48 8B D0 48 8B CB");
        if (!addr_wcm_pattern)
            addr_wcm_pattern = aob::ScanText("B9 50 7E 01 00 E8 ?? ?? ?? ?? 48 89 45 CF 48 85 C0 74 0D 49 8B D4 48 8B C8 E8 ?? ?? ?? ?? EB 03 48 8B C6 48 89 05 ?? ?? ?? ??");
        if (!addr_solo_param_pattern)
            addr_solo_param_pattern = aob::ScanText("48 8B 0D ?? ?? ?? ?? 45 33 C0 BA BA 00 00 00 E8 ?? ?? ?? ?? 48 8B E8 48 85 C0 74 4F");

        if (addr_it_roll && addr_gen_cw && addr_calc_disc && addr_get_local && addr_wcm_pattern && addr_solo_param_pattern) {
            break;
        }
        Sleep(250);
    }

    auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    Log("[Init] Base=0x%llX", static_cast<unsigned long long>(base));
    Log("[Init] ItemTableRange::RollIndex        = 0x%llX (RVA 0x%llX)",
        static_cast<unsigned long long>(addr_it_roll), addr_it_roll ? static_cast<unsigned long long>(addr_it_roll - base) : 0ULL);
    Log("[Init] GenerateCustomWeapon_Wrapper     = 0x%llX (RVA 0x%llX)",
        static_cast<unsigned long long>(addr_gen_cw), addr_gen_cw ? static_cast<unsigned long long>(addr_gen_cw - base) : 0ULL);
    Log("[Init] CalcItemDiscoveryFloat           = 0x%llX (RVA 0x%llX)",
        static_cast<unsigned long long>(addr_calc_disc), addr_calc_disc ? static_cast<unsigned long long>(addr_calc_disc - base) : 0ULL);
    Log("[Init] GetLocalPlayerItemDiscoveryFloat = 0x%llX (RVA 0x%llX)",
        static_cast<unsigned long long>(addr_get_local), addr_get_local ? static_cast<unsigned long long>(addr_get_local - base) : 0ULL);

    if (addr_calc_disc) {
        g_fnCalcItemDiscoveryFloat = reinterpret_cast<FnCalcItemDiscoveryFloat>(addr_calc_disc);
        uintptr_t dbg_va = aob::ResolveRip(addr_calc_disc + 0x0A, 4, 8);
        g_debugItemDiscovery = reinterpret_cast<float*>(dbg_va);
        Log("[Init] g_debugItemDiscovery             = 0x%llX (RVA 0x%llX, cur=%.2f)",
            static_cast<unsigned long long>(dbg_va), static_cast<unsigned long long>(dbg_va - base), *g_debugItemDiscovery);
    }
    if (addr_get_local) {
        g_fnGetLocalDiscoveryFloat = reinterpret_cast<FnGetLocalPlayerItemDiscoveryFloat>(addr_get_local);
        uintptr_t gdm_va = aob::ResolveRip(addr_get_local + 0x06, 3, 7);
        g_gameDataManPtr = reinterpret_cast<uintptr_t*>(gdm_va);
        Log("[Init] GameDataMan*                     = 0x%llX (RVA 0x%llX)",
            static_cast<unsigned long long>(gdm_va), static_cast<unsigned long long>(gdm_va - base));
    }
    if (addr_wcm_pattern) {
        uintptr_t wcm_va = aob::ResolveRip(addr_wcm_pattern + 0x23, 3, 7);
        g_worldChrManPtr = reinterpret_cast<uintptr_t*>(wcm_va);
        Log("[Init] WorldChrMan*                     = 0x%llX (RVA 0x%llX)",
            static_cast<unsigned long long>(wcm_va), static_cast<unsigned long long>(wcm_va - base));
    }
    if (addr_solo_param_pattern) {
        uintptr_t spr_va = aob::ResolveRip(addr_solo_param_pattern, 3, 7);
        g_soloParamRepoPtr = reinterpret_cast<uintptr_t*>(spr_va);
        Log("[Init] SoloParamRepository*             = 0x%llX (RVA 0x%llX)",
            static_cast<unsigned long long>(spr_va), static_cast<unsigned long long>(spr_va - base));
    }

    if (MH_Initialize() != MH_OK) {
        Log("[Init] ERROR: MH_Initialize failed!");
        return false;
    }

    bool ok_any = false;
    if (addr_it_roll) {
        MH_STATUS st = MH_CreateHook(
            reinterpret_cast<LPVOID>(addr_it_roll),
            reinterpret_cast<LPVOID>(&Hook_ItemTableRange_RollIndex),
            reinterpret_cast<LPVOID*>(&g_origItemTableRoll));
        if (st == MH_OK && MH_EnableHook(reinterpret_cast<LPVOID>(addr_it_roll)) == MH_OK) {
            Log("[Init] Enabled Hook 1: ItemTableRange::RollIndex (System A)");
            ok_any = true;
        } else {
            Log("[Init] ERROR: Failed to hook ItemTableRange::RollIndex (status=%d)", static_cast<int>(st));
        }
    }

    if (addr_gen_cw) {
        MH_STATUS st = MH_CreateHook(
            reinterpret_cast<LPVOID>(addr_gen_cw),
            reinterpret_cast<LPVOID>(&Hook_GenerateCustomWeapon_Wrapper),
            reinterpret_cast<LPVOID*>(&g_origGenCustomWeapon));
        if (st == MH_OK && MH_EnableHook(reinterpret_cast<LPVOID>(addr_gen_cw)) == MH_OK) {
            Log("[Init] Enabled Hook 2: GenerateCustomWeapon_Wrapper (System B)");
            ok_any = true;
        } else {
            Log("[Init] ERROR: Failed to hook GenerateCustomWeapon_Wrapper (status=%d)", static_cast<int>(st));
        }
    }

    talk_entry::InitTalkEntryHooks();
    overlay::InstallDx12Hooks();

    return ok_any;
}

inline void WriteLiveStateSnapshot() {
    auto cfg = GetConfigSnapshot();
    DiscoverySnapshot snap = ReadDiscoverySnapshot();
    float t = ComputeProgress(snap.effective, cfg);
    float buff_hit_pct = t * cfg.max_target_hit_chance * 100.0f;
    float wep_hit_pct = t * cfg.max_effect_hit_chance * 100.0f;

    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER uli{};
    uli.LowPart = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    int64_t ts_ms = static_cast<int64_t>((uli.QuadPart - 116444736000000000ULL) / 10000ULL);
    std::string data_dir_utf8 = JsonEscape(WideToUtf8(g_data_dir));

    std::ostringstream oss;
    oss << "{\n"
        << "  \"version\": \"0.5.0\",\n"
        << "  \"pid\": " << GetCurrentProcessId() << ",\n"
        << "  \"ts_ms\": " << ts_ms << ",\n"
        << "  \"data_dir\": \"" << data_dir_utf8 << "\",\n"
        << "  \"hooks_ready\": " << (g_hooks_ready.load() ? "true" : "false") << ",\n"
        << "  \"mod_enabled\": " << (cfg.enabled ? "true" : "false") << ",\n"
        << "  \"effective_discovery\": " << snap.effective << ",\n"
        << "  \"local_discovery\": " << snap.local << ",\n"
        << "  \"is_override\": " << (snap.is_override ? "true" : "false") << ",\n"
        << "  \"override_value\": " << snap.override_value << ",\n"
        << "  \"party_players\": " << snap.party_values.size() << ",\n"
        << "  \"party_values\": [";
    for (size_t i = 0; i < snap.party_values.size(); ++i) {
        if (i > 0) oss << ", ";
        oss << snap.party_values[i];
    }
    oss << "],\n"
        << "  \"progress\": " << t << ",\n"
        << "  \"base_discovery\": " << cfg.base_discovery << ",\n"
        << "  \"cap_discovery\": " << cfg.cap_discovery << ",\n"
        << "  \"curve_exponent\": " << cfg.curve_exponent << ",\n"
        << "  \"buff_hit_pct\": " << buff_hit_pct << ",\n"
        << "  \"weapon_hit_pct\": " << wep_hit_pct << ",\n"
        << "  \"wl_buff_count\": " << cfg.whitelist_buff_ids.size() << ",\n"
        << "  \"wl_weapon_count\": " << cfg.whitelist_effect_ids.size() << "\n"
        << "}\n";

    std::string payload = oss.str();
    WriteTextFileAtomic(g_state_path, payload);
    if (!g_shared_state_path.empty() && g_shared_state_path != g_state_path) {
        WriteTextFileAtomic(g_shared_state_path, payload);
    }
}

inline bool RebindDataDirectory(const std::filesystem::path& new_dir, const char* reason) {
    std::error_code ec;
    if (new_dir.empty() || !std::filesystem::is_directory(new_dir, ec)) {
        return false;
    }

    auto cur_canon = std::filesystem::weakly_canonical(std::filesystem::path(g_data_dir), ec);
    std::error_code ec2;
    auto new_canon = std::filesystem::weakly_canonical(new_dir, ec2);
    bool same_dir = (!ec && !ec2 && cur_canon == new_canon);

    if (!same_dir) {
        if (!g_state_path.empty()) {
            DeleteFileW(g_state_path.c_str());
        }
        g_data_dir = new_dir.wstring();
        g_cfg_path = (new_dir / L"nr_discovery_overhaul.toml").wstring();
        g_state_path = (new_dir / L"nr_discovery_overhaul_state.json").wstring();
        g_cmd_path = (new_dir / L"nr_discovery_overhaul_cmd.txt").wstring();
        std::filesystem::path log_path = new_dir / L"nr_discovery_overhaul.log";

        {
            std::lock_guard<std::mutex> lock(g_log_mtx);
            if (g_log_file.is_open()) g_log_file.close();
            g_log_file.open(log_path, std::ios::out | std::ios::app);
        }
        g_cfg_has_mtime = false;
        Log("[Session:%s] Connected data directory -> %s", reason, WideToUtf8(g_data_dir).c_str());
    }

    ReloadConfig(reason);

    // If the user already edited whitelists in-game before connecting a configurator from
    // a different directory, preserve those in-game selections and sync them to the new TOML.
    if (!same_dir && g_overlay_has_unsynced_wl) {
        ModConfig snap;
        {
            std::lock_guard<std::mutex> lock(g_cfg_mtx);
            g_cfg.whitelist_buff_ids.clear();
            for (int32_t id : g_overlay_last_buff_ids) g_cfg.whitelist_buff_ids.insert(id);
            if (!g_overlay_last_tier_pairs.empty()) {
                g_cfg.lower_to_higher_buff.clear();
                for (size_t i = 0; i + 1 < g_overlay_last_tier_pairs.size(); i += 2) {
                    if (g_overlay_last_tier_pairs[i] != g_overlay_last_tier_pairs[i + 1]) {
                        g_cfg.lower_to_higher_buff[g_overlay_last_tier_pairs[i]] = g_overlay_last_tier_pairs[i + 1];
                    }
                }
            }
            g_cfg.whitelist_effect_ids.clear();
            for (int32_t id : g_overlay_last_wep_ids) g_cfg.whitelist_effect_ids.insert(id);
            g_cfg.revision = ++g_cfg_rev_counter;
            snap = g_cfg;
        }
        if (cfg_util::SaveWhitelistsToToml(g_cfg_path, snap, g_overlay_last_buff_ids, g_overlay_last_tier_pairs, g_overlay_last_wep_ids)) {
            FILETIME ft{};
            if (QueryConfigWriteTime(ft)) {
                g_cfg_last_write = ft;
                g_cfg_has_mtime = true;
            }
            Log("[Session:%s] Synced prior in-game whitelist changes -> %s (buffs=%zu, weapons=%zu).",
                reason, WideToUtf8(g_cfg_path).c_str(), g_overlay_last_buff_ids.size(), g_overlay_last_wep_ids.size());
        }
    }
    return true;
}

inline bool ReadActiveDirPtr(std::filesystem::path& out_dir) {
    if (g_active_dir_ptr_path.empty()) return false;
    std::ifstream f{std::filesystem::path(g_active_dir_ptr_path)};
    if (!f.is_open()) return false;
    std::string utf8_dir;
    std::getline(f, utf8_dir);
    utf8_dir = cfg_util::Trim(utf8_dir);
    if (utf8_dir.empty()) return false;
    std::wstring wdir = Utf8ToWide(utf8_dir);
    if (wdir.empty()) return false;
    std::filesystem::path candidate(wdir);
    std::error_code ec;
    if (!std::filesystem::is_directory(candidate, ec)) return false;
    out_dir = std::move(candidate);
    return true;
}

inline void ApplyDiscoveryOverride(float display_val, const char* source_tag) {
    if (!g_debugItemDiscovery || !aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(g_debugItemDiscovery))) {
        Log("[%s] Cannot set discovery override: pointer unavailable.", source_tag);
        return;
    }
    if (display_val < 0.0f) {
        *g_debugItemDiscovery = -1.0f;
        Log("[%s] Debug Discovery Override -> OFF (real in-game discovery restored)", source_tag);
    } else {
        float clamped = std::clamp(display_val, 0.0f, 10000.0f);
        *g_debugItemDiscovery = clamped / 100.0f;
        Log("[%s] Debug Discovery Override -> %.1f (raw=%.3f)", source_tag, clamped, clamped / 100.0f);
    }
}

inline bool PollSingleCommandFile(const std::wstring& cmd_path) {
    if (cmd_path.empty()) return false;
    if (GetFileAttributesW(cmd_path.c_str()) == INVALID_FILE_ATTRIBUTES) return false;

    std::vector<std::string> lines;
    {
        std::ifstream f{std::filesystem::path(cmd_path)};
        if (!f.is_open()) return false;
        std::string line;
        while (std::getline(f, line)) {
            line = cfg_util::Trim(line);
            if (!line.empty()) lines.push_back(line);
        }
    }
    DeleteFileW(cmd_path.c_str());

    bool handled = false;
    for (const auto& cmd : lines) {
        if (cmd.rfind("set_discovery=", 0) == 0) {
            float val = cfg_util::ParseFloat(cmd.substr(14), -1.0f);
            ApplyDiscoveryOverride(val, "UI:Debug");
            handled = true;
        } else if (cmd.rfind("rebind=", 0) == 0) {
            std::wstring wdir = Utf8ToWide(cfg_util::Trim(cmd.substr(7)));
            if (!wdir.empty()) {
                RebindDataDirectory(std::filesystem::path(wdir), "ui-connect");
                handled = true;
            }
        } else if (cmd == "ping") {
            handled = true;
        } else if (cmd == "reload") {
            ReloadConfig("ui-button");
            handled = true;
        } else if (cmd == "snapshot") {
            DiscoverySnapshot snap = ReadDiscoverySnapshot();
            Log("[UI:Snapshot] effective=%.1f (local=%.1f, party_players=%zu, debug_override=%d)",
                snap.effective, snap.local, snap.party_values.size(), snap.is_override ? 1 : 0);
            handled = true;
        }
    }
    return handled;
}

inline bool PollUiCommandFile() {
    bool h1 = PollSingleCommandFile(g_cmd_path);
    bool h2 = false;
    if (!g_shared_cmd_path.empty() && g_shared_cmd_path != g_cmd_path) {
        h2 = PollSingleCommandFile(g_shared_cmd_path);
    }
    return h1 || h2;
}

inline void ApplyOverlaySelection(
    const std::vector<int32_t>& buff_ids,
    const std::vector<int32_t>& tier_pairs,
    const std::vector<int32_t>& wep_ids)
{
    ModConfig snap;
    {
        std::lock_guard<std::mutex> lock(g_cfg_mtx);
        g_cfg.whitelist_buff_ids.clear();
        for (int32_t id : buff_ids) g_cfg.whitelist_buff_ids.insert(id);

        if (!tier_pairs.empty()) {
            g_cfg.lower_to_higher_buff.clear();
            for (size_t i = 0; i + 1 < tier_pairs.size(); i += 2) {
                if (tier_pairs[i] != tier_pairs[i + 1]) {
                    g_cfg.lower_to_higher_buff[tier_pairs[i]] = tier_pairs[i + 1];
                }
            }
        }

        g_cfg.whitelist_effect_ids.clear();
        for (int32_t id : wep_ids) g_cfg.whitelist_effect_ids.insert(id);

        g_cfg.revision = ++g_cfg_rev_counter;
        snap = g_cfg;
        g_overlay_has_unsynced_wl = true;
        g_overlay_last_buff_ids = buff_ids;
        g_overlay_last_tier_pairs = tier_pairs;
        g_overlay_last_wep_ids = wep_ids;
    }

    bool saved = cfg_util::SaveWhitelistsToToml(g_cfg_path, snap, buff_ids, tier_pairs, wep_ids);
    if (saved) {
        FILETIME ft{};
        if (QueryConfigWriteTime(ft)) {
            g_cfg_last_write = ft;
            g_cfg_has_mtime = true;
        }
        Log("[Overlay:Save] Applied & saved to %s (buffs=%zu, pairs=%zu, weapons=%zu).",
            WideToUtf8(g_cfg_path).c_str(), buff_ids.size(), tier_pairs.size() / 2, wep_ids.size());
    } else {
        Log("[Overlay:Save] Applied in memory, but failed to write %s.", WideToUtf8(g_cfg_path).c_str());
    }

    WriteLiveStateSnapshot();
}

inline void RunBackgroundLoop() {
    uint32_t tick_count = 0;
    bool catalog_prebuilt = false;

    // Pre-compile HLSL shader bytecode off the render thread so first open has zero D3DCompile stutter
    overlay::PrecompileShadersOnBackground();

    while (g_running.load()) {
        ++tick_count;
        auto cfg = GetConfigSnapshot();

        if (!overlay::g_dx12_hooks_installed.load(std::memory_order_relaxed) && (tick_count % 20 == 0)) {
            overlay::InstallDx12Hooks();
        }

        // Asynchronously pre-build the live catalog and pre-rasterize all glyphs off the render thread
        // as soon as SoloParamRepository & CSMsgRepositoryImp are populated.
        if (!catalog_prebuilt && (tick_count % 10 == 0)) {
            if (talk_entry::ResolveMsgRepoInstance() != nullptr) {
                catalog::LiveCatalog prebuilt;
                if (catalog::BuildLiveCatalog(prebuilt, true)) {
                    overlay::PrewarmFontAtlasOnBackground(prebuilt);
                    overlay::PublishPrebuiltCatalog(std::move(prebuilt));
                    catalog_prebuilt = true;
                }
            }
        }

        bool need_state_push = false;
        if (tick_count % 2 == 0) {
            if (PollUiCommandFile()) {
                need_state_push = true;
            }
        }

        // Watch %LOCALAPPDATA%\NRDiscoveryOverhaul\active_dir.txt so launching the configurator
        // AFTER starting the game automatically connects & syncs the active directory.
        if (!g_has_sibling_toml && (tick_count % 10 == 0)) {
            FILETIME ptr_ft{};
            if (QueryFileWriteTime(g_active_dir_ptr_path, ptr_ft)) {
                if (!g_active_ptr_has_mtime || CompareFileTime(&ptr_ft, &g_active_ptr_mtime) != 0) {
                    g_active_ptr_mtime = ptr_ft;
                    g_active_ptr_has_mtime = true;
                    std::filesystem::path new_dir;
                    if (ReadActiveDirPtr(new_dir)) {
                        if (RebindDataDirectory(new_dir, "auto-connect")) {
                            need_state_push = true;
                        }
                    }
                }
            }
        }

        if (cfg.auto_reload_config && (tick_count % 20 == 0)) {
            FILETIME ft{};
            if (QueryConfigWriteTime(ft)) {
                if (!g_cfg_has_mtime || CompareFileTime(&ft, &g_cfg_last_write) != 0) {
                    ReloadConfig("auto-reload");
                    need_state_push = true;
                }
            }
        }

        if (need_state_push || (tick_count % 10 == 0)) {
            WriteLiveStateSnapshot();
        }

        Sleep(50);
    }
}

} // namespace mod
