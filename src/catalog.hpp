#pragma once

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "aob.hpp"

namespace mod {

// Forward declarations of helpers defined in hooks.hpp / talk_entry.hpp
uint8_t* FindParamDataByType(const char* target_type);
std::vector<uint8_t*> FindAllParamDataByType(const char* target_type);
uint8_t* GetParamRowData(uint8_t* param_data, uint32_t abs_row_idx);
int64_t GetParamRowId(const uint8_t* param_data, uint32_t abs_row_idx);
const wchar_t* LookupGameMsg(uint32_t fmg_id_dlc, uint32_t fmg_id_base, int32_t msg_id);
std::string WideToUtf8(const std::wstring& ws);
void Log(const char* fmt, ...);

namespace catalog {

// Exact Nightreign FMG entry IDs verified from item_dlc01.msgbnd.dcx / menu_dlc01.msgbnd.dcx
constexpr uint32_t FMG_ATTACH_EFFECT_NAME_BASE = 44;
constexpr uint32_t FMG_ATTACH_EFFECT_NAME_DLC  = 409;
constexpr uint32_t FMG_ATTACH_EFFECT_INFO_BASE = 50;
constexpr uint32_t FMG_ATTACH_EFFECT_INFO_DLC  = 410;
constexpr uint32_t FMG_PERM_BUFF_NAME_BASE     = 51;
constexpr uint32_t FMG_PERM_BUFF_NAME_DLC      = 419;
constexpr uint32_t FMG_PERM_BUFF_INFO_BASE     = 52;
constexpr uint32_t FMG_PERM_BUFF_INFO_DLC      = 420;
constexpr uint32_t FMG_GOODS_NAME_BASE         = 10;
constexpr uint32_t FMG_GOODS_NAME_DLC          = 411;
constexpr uint32_t FMG_GOODS_INFO_BASE         = 20;
constexpr uint32_t FMG_GOODS_INFO_DLC          = 412;

struct VariantItem {
    int32_t id = 0;
    std::string raw_name;
    std::string value;
    std::string info;
};

struct CatalogGroup {
    std::string group_name;
    std::string group_name_lower; // for case-insensitive ASCII search + UTF-8 substring search
    std::string info;
    std::string info_lower;
    std::string display_values;   // highest value summary for buffs; joined values for weapon passives
    std::vector<int32_t> all_ids;
    std::vector<int32_t> highest_ids;
    std::vector<VariantItem> variants;
};

struct LiveCatalog {
    std::vector<CatalogGroup> buff_groups;
    std::vector<CatalogGroup> weapon_groups;
    std::vector<int32_t> lower_to_higher_pairs;
    bool loaded = false;
};

inline std::string ToLowerAscii(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

inline std::string TrimUtf8(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && static_cast<unsigned char>(s[start]) <= 0x20) ++start;
    size_t end = s.size();
    while (end > start && static_cast<unsigned char>(s[end - 1]) <= 0x20) --end;
    return s.substr(start, end - start);
}

inline std::string CleanSingleLine(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    bool prev_space = false;
    for (char c : s) {
        if (c == '\r' || c == '\n' || c == '\t') {
            if (!prev_space && !out.empty()) {
                out.push_back(' ');
                prev_space = true;
            }
        } else {
            out.push_back(c);
            prev_space = (c == ' ');
        }
    }
    return TrimUtf8(out);
}

inline std::string FormatNumericValue(int32_t val, bool is_pct, bool ignore) {
    if (ignore || val == 0) return {};
    char buf[32];
    if (is_pct) {
        std::snprintf(buf, sizeof(buf), val > 0 ? "+%d%%" : "%d%%", val);
    } else {
        std::snprintf(buf, sizeof(buf), val > 0 ? "+%d" : "%d", val);
    }
    return buf;
}

// Convert fullwidth ASCII symbols (+-0-9%()) to halfwidth in UTF-16
inline std::wstring NormalizeFullwidthW(const std::wstring& ws) {
    std::wstring out = ws;
    for (wchar_t& ch : out) {
        switch (ch) {
            case L'＋': ch = L'+'; break;
            case L'－': ch = L'-'; break;
            case L'％': ch = L'%'; break;
            case L'（': ch = L'('; break;
            case L'）': ch = L')'; break;
            default:
                if (ch >= L'０' && ch <= L'９') {
                    ch = static_cast<wchar_t>(L'0' + (ch - L'０'));
                }
                break;
        }
    }
    return out;
}

inline std::wstring TrimW(const std::wstring& ws) {
    size_t s = 0;
    while (s < ws.size() && (ws[s] == L' ' || ws[s] == L'\t' || ws[s] == L'\r' || ws[s] == L'\n' || ws[s] == 0x3000)) ++s;
    size_t e = ws.size();
    while (e > s && (ws[e - 1] == L' ' || ws[e - 1] == L'\t' || ws[e - 1] == L'\r' || ws[e - 1] == L'\n' || ws[e - 1] == 0x3000)) --e;
    return ws.substr(s, e - s);
}

inline bool ParseNumberToken(const std::wstring& tok, bool require_sign) {
    if (tok.empty()) return false;
    size_t i = 0;
    bool has_sign = false;
    if (tok[i] == L'+' || tok[i] == L'-') {
        has_sign = true;
        ++i;
    }
    if (require_sign && !has_sign) return false;
    size_t digits = 0;
    bool dot = false;
    while (i < tok.size()) {
        if (tok[i] >= L'0' && tok[i] <= L'9') {
            ++digits;
            ++i;
        } else if (tok[i] == L'.' && !dot && digits > 0) {
            dot = true;
            ++i;
        } else {
            break;
        }
    }
    if (digits == 0) return false;
    if (i < tok.size() && tok[i] == L'%') ++i;
    return i == tok.size();
}

// Mirrors param_loader.py::normalize_group_name
inline std::pair<std::string, std::string> NormalizeGroupName(const std::wstring& raw_w) {
    std::wstring trimmed = TrimW(raw_w);
    if (trimmed.empty()) return {{}, {}};
    std::wstring norm = NormalizeFullwidthW(trimmed);

    // Case 1: trailing "(+10%)" or "(10)"
    if (norm.size() >= 3 && norm.back() == L')') {
        size_t lp = norm.rfind(L'(');
        if (lp != std::wstring::npos && lp + 1 < norm.size() - 1) {
            std::wstring inside = norm.substr(lp + 1, norm.size() - lp - 2);
            if (ParseNumberToken(inside, false)) {
                std::wstring base = TrimW(norm.substr(0, lp));
                if (!base.empty()) {
                    return {WideToUtf8(base), WideToUtf8(inside)};
                }
            }
        }
    }

    // Case 2: trailing "+10%" or "-5"
    size_t pos = norm.size();
    if (pos > 0 && norm[pos - 1] == L'%') --pos;
    size_t num_end = pos;
    while (pos > 0 && ((norm[pos - 1] >= L'0' && norm[pos - 1] <= L'9') || norm[pos - 1] == L'.')) --pos;
    if (pos < num_end && pos > 0 && (norm[pos - 1] == L'+' || norm[pos - 1] == L'-')) {
        size_t sign_pos = pos - 1;
        std::wstring suffix = norm.substr(sign_pos);
        if (ParseNumberToken(suffix, true)) {
            std::wstring base = TrimW(norm.substr(0, sign_pos));
            if (!base.empty()) {
                return {WideToUtf8(base), WideToUtf8(suffix)};
            }
        }
    }

    return {WideToUtf8(norm), {}};
}

inline std::optional<double> ParseNumericMagnitude(const std::string& val) {
    for (size_t i = 0; i < val.size(); ++i) {
        if ((val[i] >= '0' && val[i] <= '9')) {
            size_t j = i;
            bool dot = false;
            while (j < val.size()) {
                if (val[j] >= '0' && val[j] <= '9') ++j;
                else if (val[j] == '.' && !dot) { dot = true; ++j; }
                else break;
            }
            try {
                return std::stod(val.substr(i, j - i));
            } catch (...) {
                return std::nullopt;
            }
        }
    }
    return std::nullopt;
}

inline std::wstring GetMsgW(uint32_t fmg_dlc, uint32_t fmg_base, int32_t id) {
    if (id <= 0) return {};
    const wchar_t* s = LookupGameMsg(fmg_dlc, fmg_base, id);
    if (!s || !aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(s))) return {};
    size_t len = 0;
    while (len < 512 && s[len] != L'\0') ++len;
    if (len == 0) return {};
    return std::wstring(s, len);
}

inline void FinalizeGroups(std::vector<CatalogGroup>& groups, bool highest_only_summary, std::vector<int32_t>* out_pairs) {
    std::sort(groups.begin(), groups.end(), [](const CatalogGroup& a, const CatalogGroup& b) {
        int32_t ia = a.all_ids.empty() ? 0 : a.all_ids.front();
        int32_t ib = b.all_ids.empty() ? 0 : b.all_ids.front();
        if (ia != ib) return ia < ib;
        return a.group_name < b.group_name;
    });

    for (auto& g : groups) {
        std::sort(g.variants.begin(), g.variants.end(), [](const VariantItem& a, const VariantItem& b) {
            return a.id < b.id;
        });
        g.all_ids.clear();
        for (const auto& v : g.variants) g.all_ids.push_back(v.id);

        // Compute highest numeric variants & lower_to_higher pairs
        struct Scored { double num; int32_t id; size_t idx; };
        std::vector<Scored> with_num;
        for (size_t i = 0; i < g.variants.size(); ++i) {
            auto mag = ParseNumericMagnitude(g.variants[i].value);
            if (mag.has_value()) {
                with_num.push_back({*mag, g.variants[i].id, i});
            }
        }

        g.highest_ids.clear();
        std::vector<std::string> shown_vals;
        if (with_num.size() >= 2) {
            double max_num = with_num[0].num;
            for (const auto& x : with_num) if (x.num > max_num) max_num = x.num;
            int32_t best_high_id = -1;
            for (const auto& x : with_num) {
                if (std::fabs(x.num - max_num) < 1e-6) {
                    g.highest_ids.push_back(x.id);
                    if (x.id > best_high_id) best_high_id = x.id;
                }
            }
            if (out_pairs && best_high_id > 0) {
                for (const auto& x : with_num) {
                    if (x.num < max_num - 1e-6 && x.id != best_high_id) {
                        out_pairs->push_back(x.id);
                        out_pairs->push_back(best_high_id);
                    }
                }
            }
        }
        if (g.highest_ids.empty()) {
            g.highest_ids = g.all_ids;
        }

        if (highest_only_summary) {
            std::unordered_set<int32_t> hi_set(g.highest_ids.begin(), g.highest_ids.end());
            for (const auto& v : g.variants) {
                if (hi_set.count(v.id) && !v.value.empty()) {
                    if (std::find(shown_vals.begin(), shown_vals.end(), v.value) == shown_vals.end()) {
                        shown_vals.push_back(v.value);
                    }
                }
            }
        } else {
            for (const auto& v : g.variants) {
                if (!v.value.empty()) {
                    if (std::find(shown_vals.begin(), shown_vals.end(), v.value) == shown_vals.end()) {
                        shown_vals.push_back(v.value);
                    }
                }
            }
        }

        g.display_values.clear();
        for (size_t i = 0; i < shown_vals.size(); ++i) {
            if (i > 0) g.display_values += "/";
            g.display_values += shown_vals[i];
        }
        if (g.display_values.empty() && g.all_ids.size() > 1) {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%zu档", g.all_ids.size());
            g.display_values = buf;
        }

        g.group_name_lower = ToLowerAscii(g.group_name);
        g.info_lower = ToLowerAscii(g.info);
    }
}

inline bool BuildLiveCatalog(LiveCatalog& out, bool require_fmg_ready = false) {
    LARGE_INTEGER t0{}, t1{}, freq{};
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);

    uint8_t* pb_param  = FindParamDataByType("PERMANENT_BUFF_PARAM_ST");
    uint8_t* ae_param  = FindParamDataByType("ATTACHEFFECT_PARAM_ST");
    uint8_t* it_param  = FindParamDataByType("ITEMTABLE_PARAM_ST");
    if (!it_param) it_param = FindParamDataByType("ITEM_TABLE_PARAM_ST");
    uint8_t* aet_param = FindParamDataByType("ATTACHEFFECT_TABLE_PARAM_ST");

    if (!pb_param || !ae_param || !it_param || !aet_param) {
        if (!require_fmg_ready) {
            Log("[Catalog] Required PARAMs not yet resident (pb=%p ae=%p it=%p aet=%p)",
                pb_param, ae_param, it_param, aet_param);
        }
        return false;
    }

    size_t named_hits = 0;

    // 1. Parse PermanentBuffParam
    struct PbInfo { int32_t num_val; bool is_pct; bool ignore; };
    std::unordered_map<int32_t, PbInfo> pb_map;
    {
        uint16_t rows = *reinterpret_cast<const uint16_t*>(pb_param + 0x0A);
        pb_map.reserve(rows);
        for (uint32_t i = 0; i < rows; ++i) {
            int32_t rid = static_cast<int32_t>(GetParamRowId(pb_param, i));
            uint8_t* row = GetParamRowData(pb_param, i);
            if (!row) continue;
            bool ign = row[13] != 0;
            bool is_pct = row[14] == 1;
            int32_t num_val = *reinterpret_cast<const int32_t*>(row + 16);
            pb_map[rid] = {num_val, is_pct, ign};
        }
    }

    // 2. Parse AttachEffectParam
    struct AeInfo { int32_t text_id; int32_t disp_val; bool is_debuff; bool is_pct; bool ignore; };
    std::unordered_map<int32_t, AeInfo> ae_map;
    {
        uint16_t rows = *reinterpret_cast<const uint16_t*>(ae_param + 0x0A);
        ae_map.reserve(rows);
        for (uint32_t i = 0; i < rows; ++i) {
            int32_t rid = static_cast<int32_t>(GetParamRowId(ae_param, i));
            uint8_t* row = GetParamRowData(ae_param, i);
            if (!row) continue;
            int32_t text_id = *reinterpret_cast<const int32_t*>(row + 28);
            bool is_debuff = row[33] != 0;
            bool ign_val = row[35] != 0;
            bool disp_pct = row[36] != 0;
            int32_t disp_val = *reinterpret_cast<const int32_t*>(row + 48);
            ae_map[rid] = {text_id, disp_val, is_debuff, disp_pct, ign_val};
        }
    }

    // 3. Collect referenced ItemTable IDs from all ITEMLOT_PARAM_ST tables (enemy & map)
    std::unordered_set<int32_t> referenced_it;
    for (uint8_t* lot_p : FindAllParamDataByType("ITEMLOT_PARAM_ST")) {
        uint16_t rows = *reinterpret_cast<const uint16_t*>(lot_p + 0x0A);
        for (uint32_t i = 0; i < rows; ++i) {
            uint8_t* row = GetParamRowData(lot_p, i);
            if (!row) continue;
            const int32_t* ids = reinterpret_cast<const int32_t*>(row);
            const int32_t* cats = reinterpret_cast<const int32_t*>(row + 32);
            for (int j = 0; j < 8; ++j) {
                if (cats[j] == 7 && ids[j] > 0) referenced_it.insert(ids[j]);
            }
        }
    }

    // 4. Scan ItemTableParam -> Dormant Power Buffs
    struct ItEnt { int32_t cat; int32_t iid; uint16_t w; };
    std::unordered_map<int32_t, std::vector<ItEnt>> it_groups;
    it_groups.reserve(2048);
    {
        uint16_t rows = *reinterpret_cast<const uint16_t*>(it_param + 0x0A);
        for (uint32_t i = 0; i < rows; ++i) {
            int32_t rid = static_cast<int32_t>(GetParamRowId(it_param, i));
            uint8_t* row = GetParamRowData(it_param, i);
            if (!row) continue;
            int32_t cat = *reinterpret_cast<const int32_t*>(row + 4);
            int32_t iid = *reinterpret_cast<const int32_t*>(row + 8);
            uint16_t w  = *reinterpret_cast<const uint16_t*>(row + 12);
            if (w > 0) {
                it_groups[rid].push_back({cat, iid, w});
                if (cat == 7 && iid > 0) referenced_it.insert(iid);
            }
        }
    }

    std::unordered_map<std::string, size_t> buff_bucket_idx;
    std::vector<CatalogGroup> buff_groups;
    std::unordered_set<int32_t> seen_buffs;

    for (const auto& [tid, ents] : it_groups) {
        if (tid == 4200000 || ents.size() < 2) continue;
        size_t pb_hits = 0;
        for (const auto& e : ents) {
            if (e.cat == 1 && pb_map.count(e.iid)) ++pb_hits;
        }
        bool is_buff_pool = (pb_hits * 2 >= ents.size()) &&
                            (referenced_it.count(tid) > 0 || (tid >= 4200100 && tid <= 4200399) || pb_hits >= 3);
        if (!is_buff_pool) continue;

        for (const auto& e : ents) {
            if (e.cat != 1) continue;
            if (!seen_buffs.insert(e.iid).second) continue;

            int32_t iid = e.iid;
            std::wstring name_w = GetMsgW(FMG_PERM_BUFF_NAME_DLC, FMG_PERM_BUFF_NAME_BASE, iid);
            std::wstring info_w = GetMsgW(FMG_PERM_BUFF_INFO_DLC, FMG_PERM_BUFF_INFO_BASE, iid);

            auto ae_it = ae_map.find(iid);
            if (name_w.empty() && ae_it != ae_map.end() && ae_it->second.text_id > 0) {
                int32_t tid_msg = ae_it->second.text_id;
                name_w = GetMsgW(FMG_PERM_BUFF_NAME_DLC, FMG_PERM_BUFF_NAME_BASE, tid_msg);
                if (name_w.empty()) name_w = GetMsgW(FMG_ATTACH_EFFECT_NAME_DLC, FMG_ATTACH_EFFECT_NAME_BASE, tid_msg);
                if (info_w.empty()) info_w = GetMsgW(FMG_PERM_BUFF_INFO_DLC, FMG_PERM_BUFF_INFO_BASE, tid_msg);
                if (info_w.empty()) info_w = GetMsgW(FMG_ATTACH_EFFECT_INFO_DLC, FMG_ATTACH_EFFECT_INFO_BASE, tid_msg);
            }
            if (name_w.empty()) {
                int32_t base_id = (iid / 10) * 10;
                for (int32_t cand = iid - 1; cand >= base_id; --cand) {
                    std::wstring cn = GetMsgW(FMG_PERM_BUFF_NAME_DLC, FMG_PERM_BUFF_NAME_BASE, cand);
                    if (!cn.empty()) {
                        name_w = std::move(cn);
                        if (info_w.empty()) info_w = GetMsgW(FMG_PERM_BUFF_INFO_DLC, FMG_PERM_BUFF_INFO_BASE, cand);
                        break;
                    }
                }
            }
            if (name_w.empty()) {
                int32_t base_id = (iid / 10) * 10;
                name_w = GetMsgW(FMG_ATTACH_EFFECT_NAME_DLC, FMG_ATTACH_EFFECT_NAME_BASE, iid);
                if (name_w.empty()) name_w = GetMsgW(FMG_ATTACH_EFFECT_NAME_DLC, FMG_ATTACH_EFFECT_NAME_BASE, base_id);
                if (name_w.empty()) name_w = GetMsgW(FMG_GOODS_NAME_DLC, FMG_GOODS_NAME_BASE, iid);
                if (info_w.empty()) info_w = GetMsgW(FMG_ATTACH_EFFECT_INFO_DLC, FMG_ATTACH_EFFECT_INFO_BASE, iid);
                if (info_w.empty()) info_w = GetMsgW(FMG_GOODS_INFO_DLC, FMG_GOODS_INFO_BASE, iid);
            }

            if (!name_w.empty()) {
                ++named_hits;
            } else {
                wchar_t fb[32];
                std::swprintf(fb, 32, L"Buff %d", iid);
                name_w = fb;
            }

            std::string val_s;
            auto pb_it = pb_map.find(iid);
            if (pb_it != pb_map.end()) {
                val_s = FormatNumericValue(pb_it->second.num_val, pb_it->second.is_pct, pb_it->second.ignore);
            } else if (ae_it != ae_map.end()) {
                val_s = FormatNumericValue(ae_it->second.disp_val, ae_it->second.is_pct, ae_it->second.ignore);
            }

            auto [gname, suffix_val] = NormalizeGroupName(name_w);
            if (gname.empty()) gname = WideToUtf8(name_w);
            if (val_s.empty()) val_s = suffix_val;
            std::string info_s = CleanSingleLine(WideToUtf8(info_w));

            auto bit = buff_bucket_idx.find(gname);
            size_t idx = 0;
            if (bit == buff_bucket_idx.end()) {
                idx = buff_groups.size();
                buff_bucket_idx[gname] = idx;
                CatalogGroup cg;
                cg.group_name = gname;
                cg.info = info_s;
                buff_groups.push_back(std::move(cg));
            } else {
                idx = bit->second;
                if (buff_groups[idx].info.empty() && !info_s.empty()) {
                    buff_groups[idx].info = info_s;
                }
            }
            buff_groups[idx].variants.push_back({iid, WideToUtf8(name_w), val_s, info_s});
            buff_groups[idx].all_ids.push_back(iid);
        }
    }

    // 5. Scan AttachEffectTableParam -> Weapon Passives
    std::unordered_map<int32_t, std::vector<int32_t>> aet_groups;
    aet_groups.reserve(2048);
    {
        uint16_t rows = *reinterpret_cast<const uint16_t*>(aet_param + 0x0A);
        for (uint32_t i = 0; i < rows; ++i) {
            int32_t rid = static_cast<int32_t>(GetParamRowId(aet_param, i));
            uint8_t* row = GetParamRowData(aet_param, i);
            if (!row) continue;
            int32_t ae_id = *reinterpret_cast<const int32_t*>(row + 4);
            uint16_t w    = *reinterpret_cast<const uint16_t*>(row + 8);
            int16_t w_dlc = *reinterpret_cast<const int16_t*>(row + 10);
            int32_t eff_w = (w_dlc >= 0) ? static_cast<int32_t>(w_dlc) : static_cast<int32_t>(w);
            if (ae_id > 0 && eff_w > 0) {
                aet_groups[rid].push_back(ae_id);
            }
        }
    }

    std::unordered_map<std::string, size_t> wep_bucket_idx;
    std::vector<CatalogGroup> wep_groups;
    std::unordered_set<int32_t> seen_weps;

    for (const auto& [tid, ae_ids] : aet_groups) {
        if (tid < 501000000 || ae_ids.size() <= 1) continue;
        if (tid == 610000000 || tid == 620000000 || tid == 630000000) continue;
        bool is_std_deep = (tid >= 501000000 && tid <= 501600900) || (tid >= 505000000 && tid <= 505600900);
        bool is_bless    = (tid >= 810000000 && tid <= 814999999);
        bool is_special  = (tid >= 601000000 && tid <= 603999999);
        if (!is_std_deep && !is_bless && !is_special) continue;

        for (int32_t ae_id : ae_ids) {
            auto ae_it = ae_map.find(ae_id);
            if (ae_it != ae_map.end() && ae_it->second.is_debuff) continue;
            if (!seen_weps.insert(ae_id).second) continue;

            std::wstring name_w;
            std::wstring info_w;
            std::string val_s;
            if (ae_it != ae_map.end()) {
                if (ae_it->second.text_id > 0) {
                    name_w = GetMsgW(FMG_ATTACH_EFFECT_NAME_DLC, FMG_ATTACH_EFFECT_NAME_BASE, ae_it->second.text_id);
                    info_w = GetMsgW(FMG_ATTACH_EFFECT_INFO_DLC, FMG_ATTACH_EFFECT_INFO_BASE, ae_it->second.text_id);
                }
                val_s = FormatNumericValue(ae_it->second.disp_val, ae_it->second.is_pct, ae_it->second.ignore);
            }
            if (name_w.empty()) {
                name_w = GetMsgW(FMG_ATTACH_EFFECT_NAME_DLC, FMG_ATTACH_EFFECT_NAME_BASE, ae_id);
                if (info_w.empty()) info_w = GetMsgW(FMG_ATTACH_EFFECT_INFO_DLC, FMG_ATTACH_EFFECT_INFO_BASE, ae_id);
            }
            if (!name_w.empty()) {
                ++named_hits;
            } else {
                wchar_t fb[32];
                std::swprintf(fb, 32, L"\u8BCD\u6761 %d", ae_id);
                name_w = fb;
            }

            auto [gname, suffix_val] = NormalizeGroupName(name_w);
            if (gname.empty()) gname = WideToUtf8(name_w);
            if (val_s.empty()) val_s = suffix_val;
            std::string info_s = CleanSingleLine(WideToUtf8(info_w));

            auto bit = wep_bucket_idx.find(gname);
            size_t idx = 0;
            if (bit == wep_bucket_idx.end()) {
                idx = wep_groups.size();
                wep_bucket_idx[gname] = idx;
                CatalogGroup cg;
                cg.group_name = gname;
                cg.info = info_s;
                wep_groups.push_back(std::move(cg));
            } else {
                idx = bit->second;
                if (wep_groups[idx].info.empty() && !info_s.empty()) {
                    wep_groups[idx].info = info_s;
                }
            }
            wep_groups[idx].variants.push_back({ae_id, WideToUtf8(name_w), val_s, info_s});
            wep_groups[idx].all_ids.push_back(ae_id);
        }
    }

    if (require_fmg_ready && named_hits == 0) {
        return false;
    }

    out.lower_to_higher_pairs.clear();
    FinalizeGroups(buff_groups, true, &out.lower_to_higher_pairs);
    FinalizeGroups(wep_groups, false, nullptr);

    out.buff_groups = std::move(buff_groups);
    out.weapon_groups = std::move(wep_groups);
    out.loaded = !out.buff_groups.empty() || !out.weapon_groups.empty();

    QueryPerformanceCounter(&t1);
    double elapsed_ms = freq.QuadPart > 0
        ? (static_cast<double>(t1.QuadPart - t0.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart))
        : 0.0;

    Log("[Catalog] Built live in-memory catalog in %.1f ms: %zu buff groups (%zu raw, %zu tier pairs), %zu weapon groups (%zu raw), fmgHits=%zu.",
        elapsed_ms,
        out.buff_groups.size(), seen_buffs.size(), out.lower_to_higher_pairs.size() / 2,
        out.weapon_groups.size(), seen_weps.size(), named_hits);
    return out.loaded;
}

} // namespace catalog
} // namespace mod
