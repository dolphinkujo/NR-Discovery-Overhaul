#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct ModConfig {
    // [general]
    bool enabled = true;
    float base_discovery = 100.0f;
    float cap_discovery = 350.0f;
    float curve_exponent = 0.50f; // < 1.0 = diminishing marginal returns (0.5 = sqrt)
    bool team_max_discovery = true;
    bool auto_reload_config = true;

    // [dormant_power]
    bool dormant_enabled = true;
    float max_target_hit_chance = 1.00f; // Target probability [0..1] for whitelisted buffs at cap (1.0 = 100%)
    bool enable_pool_upgrade = true;
    int32_t upgrade_target_table_id = 4200300;
    float max_blue_to_purple_pool_chance = 0.85f;
    float max_special_to_numeric_pool_chance = 0.85f;
    bool cross_pool_whitelist_redirect = true;
    float max_cross_pool_redirect_chance = 1.00f;
    std::unordered_set<int32_t> whitelist_buff_ids;
    std::unordered_map<int32_t, int32_t> lower_to_higher_buff;

    // [weapon_passive]
    bool weapon_enabled = true;
    bool allow_cross_rarity = true;
    float max_tier1_to_tier2_chance = 0.85f;
    float tier3_jump_threshold = 300.0f;
    float max_tier1_to_tier3_chance = 0.85f;
    float max_tier2_to_tier3_chance = 1.00f;
    bool allow_extended_tiers = true;
    float max_extended_tier_chance = 1.00f;
    bool enable_effect_weighting = true;
    float max_effect_hit_chance = 1.00f; // Target probability [0..1] for whitelisted weapon passives at cap
    std::unordered_set<int32_t> whitelist_effect_ids;

    // [debug]
    bool debug_enabled = true;
    bool verbose_log = true;
    bool enable_hotkeys = false;

    uint64_t revision = 0;
};

namespace cfg_util {

inline std::string Trim(std::string s) {
    auto is_ws = [](unsigned char c) { return std::isspace(c) != 0; };
    while (!s.empty() && is_ws(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && is_ws(static_cast<unsigned char>(s.back()))) s.pop_back();
    return s;
}

inline std::string StripComment(const std::string& line) {
    bool in_str = false;
    for (size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '"') in_str = !in_str;
        if (!in_str && line[i] == '#') return line.substr(0, i);
    }
    return line;
}

inline bool ParseBool(const std::string& v, bool fallback) {
    std::string s = Trim(v);
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (s == "true" || s == "1") return true;
    if (s == "false" || s == "0") return false;
    return fallback;
}

inline float ParseFloat(const std::string& v, float fallback) {
    try {
        return std::stof(Trim(v));
    } catch (...) {
        return fallback;
    }
}

inline std::vector<int32_t> ParseIntArray(const std::string& raw) {
    std::vector<int32_t> out;
    std::string cur;
    for (char c : raw) {
        if ((c >= '0' && c <= '9') || c == '-') {
            cur.push_back(c);
        } else {
            if (!cur.empty()) {
                try {
                    out.push_back(static_cast<int32_t>(std::stol(cur)));
                } catch (...) {}
                cur.clear();
            }
        }
    }
    if (!cur.empty()) {
        try {
            out.push_back(static_cast<int32_t>(std::stol(cur)));
        } catch (...) {}
    }
    return out;
}

inline bool LoadConfig(const std::wstring& path, ModConfig& cfg, uint64_t next_rev) {
    std::ifstream f{std::filesystem::path(path)};
    if (!f.is_open()) return false;

    ModConfig parsed;
    parsed.revision = next_rev;

    std::string section;
    std::string line;
    bool collecting_array = false;
    std::string array_key;
    std::string array_buf;

    auto apply_kv = [&](const std::string& sec, const std::string& key, const std::string& val) {
        if (sec == "general") {
            if (key == "enabled") parsed.enabled = ParseBool(val, parsed.enabled);
            else if (key == "base_discovery") parsed.base_discovery = ParseFloat(val, parsed.base_discovery);
            else if (key == "cap_discovery") parsed.cap_discovery = ParseFloat(val, parsed.cap_discovery);
            else if (key == "curve_exponent") parsed.curve_exponent = std::clamp(ParseFloat(val, parsed.curve_exponent), 0.10f, 3.0f);
            else if (key == "team_max_discovery") parsed.team_max_discovery = ParseBool(val, parsed.team_max_discovery);
            else if (key == "auto_reload_config") parsed.auto_reload_config = ParseBool(val, parsed.auto_reload_config);
        } else if (sec == "dormant_power") {
            if (key == "enabled") parsed.dormant_enabled = ParseBool(val, parsed.dormant_enabled);
            else if (key == "max_target_hit_chance") parsed.max_target_hit_chance = std::clamp(ParseFloat(val, parsed.max_target_hit_chance), 0.0f, 1.0f);
            else if (key == "enable_pool_upgrade") parsed.enable_pool_upgrade = ParseBool(val, parsed.enable_pool_upgrade);
            else if (key == "upgrade_target_table_id") {
                try { parsed.upgrade_target_table_id = static_cast<int32_t>(std::stol(Trim(val))); } catch (...) {}
            }
            else if (key == "max_blue_to_purple_pool_chance") parsed.max_blue_to_purple_pool_chance = std::clamp(ParseFloat(val, parsed.max_blue_to_purple_pool_chance), 0.0f, 1.0f);
            else if (key == "max_special_to_numeric_pool_chance") parsed.max_special_to_numeric_pool_chance = std::clamp(ParseFloat(val, parsed.max_special_to_numeric_pool_chance), 0.0f, 1.0f);
            else if (key == "cross_pool_whitelist_redirect") parsed.cross_pool_whitelist_redirect = ParseBool(val, parsed.cross_pool_whitelist_redirect);
            else if (key == "max_cross_pool_redirect_chance") parsed.max_cross_pool_redirect_chance = std::clamp(ParseFloat(val, parsed.max_cross_pool_redirect_chance), 0.0f, 1.0f);
            else if (key == "whitelist_buff_ids") {
                parsed.whitelist_buff_ids.clear();
                for (int32_t id : ParseIntArray(val)) {
                    parsed.whitelist_buff_ids.insert(id);
                }
            }
            else if (key == "same_name_tier_pairs") {
                parsed.lower_to_higher_buff.clear();
                auto arr = ParseIntArray(val);
                for (size_t i = 0; i + 1 < arr.size(); i += 2) {
                    if (arr[i] != arr[i + 1]) {
                        parsed.lower_to_higher_buff[arr[i]] = arr[i + 1];
                    }
                }
            }
        } else if (sec == "weapon_passive") {
            if (key == "enabled") parsed.weapon_enabled = ParseBool(val, parsed.weapon_enabled);
            else if (key == "allow_cross_rarity") parsed.allow_cross_rarity = ParseBool(val, parsed.allow_cross_rarity);
            else if (key == "max_tier1_to_tier2_chance") parsed.max_tier1_to_tier2_chance = std::clamp(ParseFloat(val, parsed.max_tier1_to_tier2_chance), 0.0f, 1.0f);
            else if (key == "tier3_jump_threshold") parsed.tier3_jump_threshold = std::max(0.0f, ParseFloat(val, parsed.tier3_jump_threshold));
            else if (key == "max_tier1_to_tier3_chance") parsed.max_tier1_to_tier3_chance = std::clamp(ParseFloat(val, parsed.max_tier1_to_tier3_chance), 0.0f, 1.0f);
            else if (key == "max_tier2_to_tier3_chance") parsed.max_tier2_to_tier3_chance = std::clamp(ParseFloat(val, parsed.max_tier2_to_tier3_chance), 0.0f, 1.0f);
            else if (key == "allow_extended_tiers") parsed.allow_extended_tiers = ParseBool(val, parsed.allow_extended_tiers);
            else if (key == "max_extended_tier_chance") parsed.max_extended_tier_chance = std::clamp(ParseFloat(val, parsed.max_extended_tier_chance), 0.0f, 1.0f);
            else if (key == "enable_effect_weighting") parsed.enable_effect_weighting = ParseBool(val, parsed.enable_effect_weighting);
            else if (key == "max_effect_hit_chance") parsed.max_effect_hit_chance = std::clamp(ParseFloat(val, parsed.max_effect_hit_chance), 0.0f, 1.0f);
            else if (key == "whitelist_effect_ids") {
                parsed.whitelist_effect_ids.clear();
                for (int32_t id : ParseIntArray(val)) {
                    parsed.whitelist_effect_ids.insert(id);
                }
            }
        } else if (sec == "debug") {
            if (key == "enabled") parsed.debug_enabled = ParseBool(val, parsed.debug_enabled);
            else if (key == "verbose_log") parsed.verbose_log = ParseBool(val, parsed.verbose_log);
            else if (key == "enable_hotkeys") parsed.enable_hotkeys = ParseBool(val, parsed.enable_hotkeys);
        }
    };

    while (std::getline(f, line)) {
        std::string clean = Trim(StripComment(line));
        if (clean.empty()) continue;

        if (collecting_array) {
            array_buf += " " + clean;
            if (clean.find(']') != std::string::npos) {
                apply_kv(section, array_key, array_buf);
                collecting_array = false;
                array_key.clear();
                array_buf.clear();
            }
            continue;
        }

        if (clean.front() == '[' && clean.back() == ']') {
            section = Trim(clean.substr(1, clean.size() - 2));
            continue;
        }

        auto eq = clean.find('=');
        if (eq == std::string::npos) continue;
        std::string key = Trim(clean.substr(0, eq));
        std::string val = Trim(clean.substr(eq + 1));

        if (!val.empty() && val.front() == '[' && val.find(']') == std::string::npos) {
            collecting_array = true;
            array_key = key;
            array_buf = val;
            continue;
        }
        apply_kv(section, key, val);
    }

    if (parsed.cap_discovery <= parsed.base_discovery) {
        parsed.cap_discovery = parsed.base_discovery + 100.0f;
    }
    cfg = std::move(parsed);
    return true;
}

inline std::string FormatIntArrayToml(const std::vector<int32_t>& ids) {
    std::ostringstream oss;
    oss << "[";
    for (size_t i = 0; i < ids.size(); ++i) {
        if (i > 0) oss << ", ";
        oss << ids[i];
    }
    oss << "]";
    return oss.str();
}

inline std::string BuildDefaultToml(
    const ModConfig& cfg,
    const std::vector<int32_t>& buff_ids,
    const std::vector<int32_t>& tier_pairs,
    const std::vector<int32_t>& wep_ids)
{
    auto bstr = [](bool v) { return v ? "true" : "false"; };
    auto fstr = [](float v) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.2f", v);
        return std::string(buf);
    };

    std::ostringstream oss;
    oss << "[general]\n"
        << "enabled = " << bstr(cfg.enabled) << "\n"
        << "base_discovery = " << fstr(cfg.base_discovery) << "\n"
        << "cap_discovery = " << fstr(cfg.cap_discovery) << "\n"
        << "curve_exponent = " << fstr(cfg.curve_exponent) << "\n"
        << "team_max_discovery = " << bstr(cfg.team_max_discovery) << "\n"
        << "auto_reload_config = " << bstr(cfg.auto_reload_config) << "\n\n"
        << "[dormant_power]\n"
        << "enabled = " << bstr(cfg.dormant_enabled) << "\n"
        << "max_target_hit_chance = " << fstr(cfg.max_target_hit_chance) << "\n"
        << "enable_pool_upgrade = " << bstr(cfg.enable_pool_upgrade) << "\n"
        << "upgrade_target_table_id = " << cfg.upgrade_target_table_id << "\n"
        << "max_blue_to_purple_pool_chance = " << fstr(cfg.max_blue_to_purple_pool_chance) << "\n"
        << "max_special_to_numeric_pool_chance = " << fstr(cfg.max_special_to_numeric_pool_chance) << "\n"
        << "cross_pool_whitelist_redirect = " << bstr(cfg.cross_pool_whitelist_redirect) << "\n"
        << "max_cross_pool_redirect_chance = " << fstr(cfg.max_cross_pool_redirect_chance) << "\n"
        << "whitelist_buff_ids = " << FormatIntArrayToml(buff_ids) << "\n"
        << "same_name_tier_pairs = " << FormatIntArrayToml(tier_pairs) << "\n\n"
        << "[weapon_passive]\n"
        << "enabled = " << bstr(cfg.weapon_enabled) << "\n"
        << "allow_cross_rarity = " << bstr(cfg.allow_cross_rarity) << "\n"
        << "max_tier1_to_tier2_chance = " << fstr(cfg.max_tier1_to_tier2_chance) << "\n"
        << "tier3_jump_threshold = " << fstr(cfg.tier3_jump_threshold) << "\n"
        << "max_tier1_to_tier3_chance = " << fstr(cfg.max_tier1_to_tier3_chance) << "\n"
        << "max_tier2_to_tier3_chance = " << fstr(cfg.max_tier2_to_tier3_chance) << "\n"
        << "allow_extended_tiers = " << bstr(cfg.allow_extended_tiers) << "\n"
        << "max_extended_tier_chance = " << fstr(cfg.max_extended_tier_chance) << "\n"
        << "enable_effect_weighting = " << bstr(cfg.enable_effect_weighting) << "\n"
        << "max_effect_hit_chance = " << fstr(cfg.max_effect_hit_chance) << "\n"
        << "whitelist_effect_ids = " << FormatIntArrayToml(wep_ids) << "\n\n"
        << "[debug]\n"
        << "enabled = " << bstr(cfg.debug_enabled) << "\n"
        << "verbose_log = " << bstr(cfg.verbose_log) << "\n"
        << "enable_hotkeys = " << bstr(cfg.enable_hotkeys) << "\n";
    return oss.str();
}

// Updates only whitelist_buff_ids, same_name_tier_pairs, and whitelist_effect_ids in-place
// while preserving all other sections, keys, and comments. Creates a default TOML if absent.
inline bool SaveWhitelistsToToml(
    const std::wstring& path,
    const ModConfig& cfg,
    const std::vector<int32_t>& buff_ids,
    const std::vector<int32_t>& tier_pairs,
    const std::vector<int32_t>& wep_ids)
{
    if (path.empty()) return false;
    std::filesystem::path fpath(path);
    std::error_code ec;
    if (fpath.has_parent_path()) {
        std::filesystem::create_directories(fpath.parent_path(), ec);
    }

    std::string output;
    std::ifstream in{fpath};
    if (!in.is_open()) {
        output = BuildDefaultToml(cfg, buff_ids, tier_pairs, wep_ids);
    } else {
        std::vector<std::string> lines;
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            lines.push_back(std::move(line));
        }
        in.close();

        bool wrote_buff = false;
        bool wrote_pairs = false;
        bool wrote_wep = false;
        bool has_dormant_sec = false;
        bool has_weapon_sec = false;

        std::vector<std::string> out_lines;
        out_lines.reserve(lines.size() + 8);

        std::string cur_sec;
        bool skipping_multiline = false;

        auto flush_missing_in_section = [&](const std::string& sec) {
            if (sec == "dormant_power") {
                if (!wrote_buff) {
                    out_lines.push_back("whitelist_buff_ids = " + FormatIntArrayToml(buff_ids));
                    wrote_buff = true;
                }
                if (!wrote_pairs) {
                    out_lines.push_back("same_name_tier_pairs = " + FormatIntArrayToml(tier_pairs));
                    wrote_pairs = true;
                }
            } else if (sec == "weapon_passive") {
                if (!wrote_wep) {
                    out_lines.push_back("whitelist_effect_ids = " + FormatIntArrayToml(wep_ids));
                    wrote_wep = true;
                }
            }
        };

        for (size_t i = 0; i < lines.size(); ++i) {
            const std::string& raw = lines[i];
            std::string clean = Trim(StripComment(raw));

            if (skipping_multiline) {
                if (clean.find(']') != std::string::npos) {
                    skipping_multiline = false;
                }
                continue;
            }

            if (!clean.empty() && clean.front() == '[' && clean.back() == ']') {
                flush_missing_in_section(cur_sec);
                cur_sec = Trim(clean.substr(1, clean.size() - 2));
                if (cur_sec == "dormant_power") has_dormant_sec = true;
                if (cur_sec == "weapon_passive") has_weapon_sec = true;
                out_lines.push_back(raw);
                continue;
            }

            auto eq = clean.find('=');
            if (eq != std::string::npos) {
                std::string key = Trim(clean.substr(0, eq));
                std::string val = Trim(clean.substr(eq + 1));
                bool is_target =
                    (cur_sec == "dormant_power" && (key == "whitelist_buff_ids" || key == "same_name_tier_pairs")) ||
                    (cur_sec == "weapon_passive" && key == "whitelist_effect_ids");

                if (is_target) {
                    if (!val.empty() && val.front() == '[' && val.find(']') == std::string::npos) {
                        skipping_multiline = true;
                    }
                    if (cur_sec == "dormant_power" && key == "whitelist_buff_ids") {
                        out_lines.push_back("whitelist_buff_ids = " + FormatIntArrayToml(buff_ids));
                        wrote_buff = true;
                    } else if (cur_sec == "dormant_power" && key == "same_name_tier_pairs") {
                        out_lines.push_back("same_name_tier_pairs = " + FormatIntArrayToml(tier_pairs));
                        wrote_pairs = true;
                    } else if (cur_sec == "weapon_passive" && key == "whitelist_effect_ids") {
                        out_lines.push_back("whitelist_effect_ids = " + FormatIntArrayToml(wep_ids));
                        wrote_wep = true;
                    }
                    continue;
                }
            }

            out_lines.push_back(raw);
        }

        flush_missing_in_section(cur_sec);

        if (!has_dormant_sec) {
            out_lines.push_back("");
            out_lines.push_back("[dormant_power]");
            out_lines.push_back("whitelist_buff_ids = " + FormatIntArrayToml(buff_ids));
            out_lines.push_back("same_name_tier_pairs = " + FormatIntArrayToml(tier_pairs));
        }
        if (!has_weapon_sec) {
            out_lines.push_back("");
            out_lines.push_back("[weapon_passive]");
            out_lines.push_back("whitelist_effect_ids = " + FormatIntArrayToml(wep_ids));
        }

        std::ostringstream oss;
        for (const auto& l : out_lines) {
            oss << l << "\n";
        }
        output = oss.str();
    }

    std::wstring tmp_path = path + L".tmp";
    {
        std::ofstream out{std::filesystem::path(tmp_path), std::ios::out | std::ios::trunc | std::ios::binary};
        if (!out.is_open()) return false;
        out.write(output.data(), static_cast<std::streamsize>(output.size()));
        if (!out.good()) return false;
    }
    return MoveFileExW(tmp_path.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

} // namespace cfg_util
