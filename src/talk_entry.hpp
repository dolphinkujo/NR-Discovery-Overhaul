#pragma once

#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstring>

#include "aob.hpp"
#include "MinHook.h"

namespace mod {

void Log(const char* fmt, ...);
void RequestOpenOverlay();

namespace talk_entry {

constexpr int32_t TALK_ID_RELIC_ALTAR = 604001000;
constexpr int32_t FLAG_RELIC_RITES    = 7434;

constexpr int32_t CHOICE_ID_RELIC     = 1;
constexpr int32_t CHOICE_ID_OBSERVE   = 77;
constexpr int32_t CHOICE_ID_LEAVE     = 99;

// Unused high EventTextForTalk message IDs synthesized dynamically in memory
constexpr int32_t MSG_ID_OBSERVE      = 98989777;
constexpr int32_t MSG_ID_RELIC        = 98989778;
constexpr int32_t MSG_ID_LEAVE        = 98989779;

constexpr uint32_t FMG_EVENT_TEXT_TALK_BASE = 33;
constexpr uint32_t FMG_EVENT_TEXT_TALK_DLC  = 507;

struct EzStateRawValue {
    union {
        int32_t i32;
        float f32;
        uint64_t raw;
    };
    int32_t type; // 1 = Float32, 2 = Int32, 3 = String
    int32_t pad;

    int32_t as_int(int32_t fallback = 0) const {
        if (type == 2) return i32;
        if (type == 1) return static_cast<int32_t>(f32);
        return fallback;
    }
};

struct TalkListEntry {
    int32_t msg_id;
    int32_t choice_id;
    int32_t unk8;
    uint8_t unkC;
    uint8_t pad[3];
};

using FnTalkEventInvoke    = void(__fastcall*)(void* self, void* evt);
using FnTalkEnvInvoke      = EzStateRawValue*(__fastcall*)(void* self, EzStateRawValue* out_val, void* query);
using FnMsgRepoGetMsg      = const wchar_t*(__fastcall*)(void* msg_repo, uint32_t category, uint32_t fmg_id, int32_t msg_id);
using FnGetEventTextTalk   = const wchar_t*(__fastcall*)(void* msg_repo, int32_t msg_id);
using FnAddTalkListEntry   = uint8_t(__fastcall*)(void* talk_list, const TalkListEntry* entry);
using FnClearTalkList      = void(__fastcall*)(void* talk_list);
using FnShowTalkListMenu   = void(__fastcall*)(void* npc_menu_state, int32_t talk_id, uint8_t flag1, uint8_t flag2);
using FnCheckMenuOpen      = uint8_t(__fastcall*)(void* npc_menu_state, int32_t menu_type);
using FnSetEventFlagSimple = void(__fastcall*)(void* event_flag_man, const uint32_t* flag_id, uint8_t value);

inline FnTalkEventInvoke    g_origTalkEventInvoke = nullptr;
inline FnTalkEnvInvoke      g_origTalkEnvInvoke   = nullptr;
inline FnMsgRepoGetMsg      g_origGetMsg          = nullptr;
inline FnMsgRepoGetMsg      g_fnGetMsgRaw         = nullptr;
inline FnGetEventTextTalk   g_origGetEventTalk    = nullptr;
inline FnAddTalkListEntry   g_fnAddTalkListEntry  = nullptr;
inline FnClearTalkList      g_fnClearTalkList     = nullptr;
inline FnShowTalkListMenu   g_fnShowTalkListMenu  = nullptr;
inline FnCheckMenuOpen      g_fnCheckMenuOpen     = nullptr;
inline FnSetEventFlagSimple g_fnSetEventFlag      = nullptr;

inline uintptr_t*           g_csMenuManPtr        = nullptr;
inline uintptr_t*           g_eventFlagManPtr     = nullptr;
inline uintptr_t*           g_csMsgRepoPtr        = nullptr;
inline std::atomic<void*>   g_msgRepoInstance{nullptr};

// Per-interaction state (accessed on the game main thread)
inline bool     g_talk_seen_list       = false;
inline bool     g_talk_injected        = false;
inline bool     g_talk_triggered_open  = false;
inline bool     g_vanilla_menu_active  = false;
inline void*    g_vanilla_menu_state   = nullptr;
inline uint64_t g_vanilla_opened_tick  = 0;

inline int32_t ReadEventId(void* evt) {
    if (!aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(evt))) return -1;
    uintptr_t vt = *reinterpret_cast<const uintptr_t*>(evt);
    if (!aob::IsValidUserPtr(vt)) return -1;
    using FnGetId = int32_t(__fastcall*)(void*);
    auto fn = reinterpret_cast<FnGetId>(*reinterpret_cast<const uintptr_t*>(vt + 0x10));
    if (!aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(fn))) return -1;
    return fn(evt);
}

inline int32_t ReadEventArgCount(void* evt) {
    if (!aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(evt))) return 0;
    uintptr_t vt = *reinterpret_cast<const uintptr_t*>(evt);
    if (!aob::IsValidUserPtr(vt)) return 0;
    using FnGetCount = int32_t(__fastcall*)(void*);
    auto fn = reinterpret_cast<FnGetCount>(*reinterpret_cast<const uintptr_t*>(vt + 0x18));
    if (!aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(fn))) return 0;
    return fn(evt);
}

inline int32_t ReadEventIntArg(void* evt, int32_t idx, int32_t fallback = 0) {
    if (ReadEventArgCount(evt) <= idx) return fallback;
    uintptr_t vt = *reinterpret_cast<const uintptr_t*>(evt);
    using FnGetArg = const EzStateRawValue*(__fastcall*)(void*, int32_t);
    auto fn = reinterpret_cast<FnGetArg>(*reinterpret_cast<const uintptr_t*>(vt + 0x20));
    if (!aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(fn))) return fallback;
    const EzStateRawValue* v = fn(evt, idx);
    if (!aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(v))) return fallback;
    return v->as_int(fallback);
}

inline int32_t ReadEnvId(void* query) {
    if (!aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(query))) return -1;
    uintptr_t vt = *reinterpret_cast<const uintptr_t*>(query);
    if (!aob::IsValidUserPtr(vt)) return -1;
    using FnGetId = int32_t(__fastcall*)(void*);
    auto fn = reinterpret_cast<FnGetId>(*reinterpret_cast<const uintptr_t*>(vt + 0x08));
    if (!aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(fn))) return -1;
    return fn(query);
}

inline int32_t ReadEnvArgCount(void* query) {
    if (!aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(query))) return 0;
    uintptr_t vt = *reinterpret_cast<const uintptr_t*>(query);
    if (!aob::IsValidUserPtr(vt)) return 0;
    using FnGetCount = int32_t(__fastcall*)(void*);
    auto fn = reinterpret_cast<FnGetCount>(*reinterpret_cast<const uintptr_t*>(vt + 0x10));
    if (!aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(fn))) return 0;
    return fn(query);
}

inline int32_t ReadEnvIntArg(void* query, int32_t idx, int32_t fallback = 0) {
    if (ReadEnvArgCount(query) <= idx) return fallback;
    uintptr_t vt = *reinterpret_cast<const uintptr_t*>(query);
    using FnGetArg = EzStateRawValue*(__fastcall*)(void*, EzStateRawValue*, int32_t);
    auto fn = reinterpret_cast<FnGetArg>(*reinterpret_cast<const uintptr_t*>(vt + 0x18));
    if (!aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(fn))) return fallback;
    EzStateRawValue tmp{};
    tmp.i32 = fallback;
    tmp.type = 2;
    EzStateRawValue* res = fn(query, &tmp, idx);
    if (!aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(res))) return fallback;
    return res->as_int(fallback);
}

inline void* GetTalkMenuListPtr() {
    if (!g_csMenuManPtr || !aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(g_csMenuManPtr))) return nullptr;
    uintptr_t mm = *g_csMenuManPtr;
    if (!aob::IsValidUserPtr(mm)) return nullptr;
    uintptr_t sub = *reinterpret_cast<const uintptr_t*>(mm + 0xA0);
    if (!aob::IsValidUserPtr(sub)) return nullptr;
    return reinterpret_cast<void*>(sub + 0x188);
}

inline int32_t ReadTalkListResultRaw() {
    void* tl = GetTalkMenuListPtr();
    if (!tl) return -1;
    return *reinterpret_cast<const int32_t*>(reinterpret_cast<uintptr_t>(tl) + 0x08);
}

inline void WriteTalkListResultRaw(int32_t val) {
    void* tl = GetTalkMenuListPtr();
    if (!tl) return;
    *reinterpret_cast<int32_t*>(reinterpret_cast<uintptr_t>(tl) + 0x08) = val;
}

inline bool AddTalkOption(int32_t choice_id, int32_t msg_id) {
    if (!g_fnAddTalkListEntry) return false;
    void* tl = GetTalkMenuListPtr();
    if (!tl) return false;
    TalkListEntry ent{};
    ent.msg_id = msg_id;
    ent.choice_id = choice_id;
    ent.unk8 = -1; // matches native AddTalkListDataEx(choice, msg, -1, 0, 0)
    ent.unkC = 0;
    return g_fnAddTalkListEntry(tl, &ent) != 0;
}

inline bool TryDispatchObserveChoice(const char* source) {
    if (g_talk_triggered_open) return false;
    if (ReadTalkListResultRaw() != CHOICE_ID_OBSERVE) return false;
    g_talk_triggered_open = true;
    WriteTalkListResultRaw(CHOICE_ID_LEAVE);
    RequestOpenOverlay();
    Log("[TalkEntry] User selected '观测' (%s) -> exiting talk cleanly and opening overlay.", source);
    return true;
}

inline bool SetGameEventFlag(uint32_t flag_id, bool value) {
    if (!g_fnSetEventFlag || !g_eventFlagManPtr || !aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(g_eventFlagManPtr))) {
        return false;
    }
    uintptr_t efm = *g_eventFlagManPtr;
    if (!aob::IsValidUserPtr(efm)) return false;
    g_fnSetEventFlag(reinterpret_cast<void*>(efm), &flag_id, value ? 1 : 0);
    return true;
}

inline const wchar_t* LookupCustomTalkText(int32_t msg_id) {
    if (msg_id == MSG_ID_OBSERVE) return L"\u89C2\u6D4B";                     // 观测
    if (msg_id == MSG_ID_RELIC)   return L"\u9057\u7269\u4EEA\u5F0F";         // 遗物仪式
    if (msg_id == MSG_ID_LEAVE)   return L"\u79BB\u5F00";                     // 离开
    return nullptr;
}

inline const wchar_t* __fastcall Hook_GetEventTextForTalk(void* msg_repo, int32_t msg_id) {
    if (msg_repo && !g_msgRepoInstance.load(std::memory_order_relaxed)) {
        g_msgRepoInstance.store(msg_repo, std::memory_order_release);
    }
    if (const wchar_t* custom = LookupCustomTalkText(msg_id)) {
        return custom;
    }
    return g_origGetEventTalk(msg_repo, msg_id);
}

inline const wchar_t* __fastcall Hook_FD4MsgRepository_GetMsg(
    void* msg_repo,
    uint32_t category,
    uint32_t fmg_id,
    int32_t msg_id)
{
    if (msg_repo && !g_msgRepoInstance.load(std::memory_order_relaxed)) {
        g_msgRepoInstance.store(msg_repo, std::memory_order_release);
    }

    if (fmg_id == FMG_EVENT_TEXT_TALK_DLC || fmg_id == FMG_EVENT_TEXT_TALK_BASE) {
        if (const wchar_t* custom = LookupCustomTalkText(msg_id)) {
            return custom;
        }
    }

    return g_origGetMsg(msg_repo, category, fmg_id, msg_id);
}

inline void __fastcall Hook_CSEzStateTalkEvent_Invoke(void* self, void* evt) {
    if (!self || !evt || !aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(self))) {
        g_origTalkEventInvoke(self, evt);
        return;
    }

    int32_t talk_id = *reinterpret_cast<const int32_t*>(reinterpret_cast<uintptr_t>(self) + 0x18);
    if (talk_id == TALK_ID_RELIC_ALTAR) {
        int32_t event_id = ReadEventId(evt);

        if (event_id == 20) {
            // ClearTalkListData
            g_talk_seen_list = true;
            g_talk_injected = false;
            g_talk_triggered_open = false;
        } else if (event_id == 149 || event_id == 19) {
            // AddTalkListDataEx / AddTalkListData
            g_talk_seen_list = true;
            int32_t choice_id = ReadEventIntArg(evt, 1, -1);
            if (choice_id == CHOICE_ID_LEAVE && !g_talk_injected) {
                if (AddTalkOption(CHOICE_ID_OBSERVE, MSG_ID_OBSERVE)) {
                    g_talk_injected = true;
                    Log("[TalkEntry] Injected '观测' option before Leave in Relic Rites talk list.");
                }
            }
        } else if (event_id == 150 || event_id == 10) {
            // ShowTalkListMenuEx / ShowShopMessage
            g_talk_seen_list = true;
            if (!g_talk_injected) {
                if (AddTalkOption(CHOICE_ID_OBSERVE, MSG_ID_OBSERVE)) {
                    g_talk_injected = true;
                    Log("[TalkEntry] Injected '观测' option before ShowTalkListMenu.");
                }
            }
        } else if (event_id == 11) {
            // SetEventFlag(flag_id, val)
            int32_t flag_id = ReadEventIntArg(evt, 1, -1);
            int32_t flag_val = ReadEventIntArg(evt, 2, 0);
            if (flag_id == FLAG_RELIC_RITES && flag_val != 0 && !g_talk_seen_list) {
                // Vanilla environment: Relic Rites altar opened directly without a TalkList.
                // Present a native 3-item TalkList ("遗物仪式" / "观测" / "离开").
                uintptr_t npc_talk = *reinterpret_cast<const uintptr_t*>(reinterpret_cast<uintptr_t>(self) + 0x10);
                void* npc_menu_state = aob::IsValidUserPtr(npc_talk)
                    ? *reinterpret_cast<void* const*>(npc_talk + 0xA0)
                    : nullptr;
                void* tl = GetTalkMenuListPtr();

                if (tl && npc_menu_state && g_fnClearTalkList && g_fnAddTalkListEntry && g_fnShowTalkListMenu) {
                    g_fnClearTalkList(tl);
                    AddTalkOption(CHOICE_ID_RELIC, MSG_ID_RELIC);
                    AddTalkOption(CHOICE_ID_OBSERVE, MSG_ID_OBSERVE);
                    AddTalkOption(CHOICE_ID_LEAVE, MSG_ID_LEAVE);
                    g_fnShowTalkListMenu(npc_menu_state, TALK_ID_RELIC_ALTAR, 0, 0);

                    g_vanilla_menu_active = true;
                    g_vanilla_menu_state = npc_menu_state;
                    g_vanilla_opened_tick = GetTickCount64();
                    Log("[TalkEntry] Vanilla Relic Rites intercepted -> opened native talk menu.");
                    return; // Suppress direct SetEventFlag(7434, 1) until user selects option 1
                }
            }
        } else if (event_id == 9 || event_id == 71) {
            // Talk session ending: catch any observe choice if S10 was bypassed
            if (g_talk_injected) {
                TryDispatchObserveChoice("end-talk");
            }
            g_talk_seen_list = false;
            g_talk_injected = false;
            g_talk_triggered_open = false;
            g_vanilla_menu_active = false;
            g_vanilla_menu_state = nullptr;
        }
    }

    g_origTalkEventInvoke(self, evt);
}

inline EzStateRawValue* __fastcall Hook_CSEzStateTalkEnv_Invoke(
    void* self,
    EzStateRawValue* out_val,
    void* query)
{
    if (!self || !out_val || !query || !aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(self))) {
        return g_origTalkEnvInvoke(self, out_val, query);
    }

    int32_t talk_id = *reinterpret_cast<const int32_t*>(reinterpret_cast<uintptr_t>(self) + 0x10);
    if (talk_id == TALK_ID_RELIC_ALTAR) {
        int32_t env_id = ReadEnvId(query);

        // Mode A: Any TalkList-based t604001000 reading GetTalkListMenuResult (or closing menu)
        if (env_id == 23) {
            EzStateRawValue* res = g_origTalkEnvInvoke(self, out_val, query);
            if (res && res->as_int(-1) == CHOICE_ID_OBSERVE) {
                WriteTalkListResultRaw(CHOICE_ID_LEAVE);
                res->i32 = CHOICE_ID_LEAVE;
                res->type = 2;
                if (!g_talk_triggered_open) {
                    g_talk_triggered_open = true;
                    RequestOpenOverlay();
                    Log("[TalkEntry] User selected '观测' (env23) -> exiting talk cleanly and opening overlay.");
                }
            }
            return res;
        }

        if (g_talk_injected && !g_talk_triggered_open && env_id == 59) {
            EzStateRawValue* res = g_origTalkEnvInvoke(self, out_val, query);
            if (res && res->as_int(1) == 0) {
                if (!TryDispatchObserveChoice("menu-close")) {
                    int32_t raw_choice = ReadTalkListResultRaw();
                    Log("[TalkEntry] TalkList closed without observe (choice=%d).", raw_choice);
                }
            }
            return res;
        }

        // Mode B: Vanilla t604001000 polling GetEventFlag(7434) while our synthesized TalkList is open
        if (g_vanilla_menu_active && env_id == 15) {
            int32_t flag_id = ReadEnvIntArg(query, 1, -1);
            if (flag_id == FLAG_RELIC_RITES) {
                bool menu_open = false;
                if (g_fnCheckMenuOpen && g_vanilla_menu_state) {
                    menu_open = (g_fnCheckMenuOpen(g_vanilla_menu_state, 1) != 0);
                }
                int32_t cur_choice = ReadTalkListResultRaw();
                uint64_t elapsed = GetTickCount64() - g_vanilla_opened_tick;

                // Keep ESD waiting while TalkList is open (or within 120ms startup grace)
                if (menu_open || (elapsed < 120ULL && cur_choice < 0)) {
                    out_val->i32 = 1;
                    out_val->type = 2;
                    return out_val;
                }

                // TalkList closed -> dispatch selection
                g_vanilla_menu_active = false;
                g_vanilla_menu_state = nullptr;
                WriteTalkListResultRaw(-1);

                if (cur_choice == CHOICE_ID_RELIC) {
                    Log("[TalkEntry] Vanilla talk choice -> Relic Rites (setting flag 7434=1).");
                    SetGameEventFlag(FLAG_RELIC_RITES, true);
                    out_val->i32 = 1;
                    out_val->type = 2;
                    return out_val;
                }
                if (cur_choice == CHOICE_ID_OBSERVE) {
                    Log("[TalkEntry] Vanilla talk choice -> '观测' (opening overlay).");
                    RequestOpenOverlay();
                }
                out_val->i32 = 0;
                out_val->type = 2;
                return out_val;
            }
        }
    }

    return g_origTalkEnvInvoke(self, out_val, query);
}

inline bool InitTalkEntryHooks() {
    uintptr_t addr_talk_evt  = aob::ScanText("48 8B C4 48 89 58 18 55 56 57 41 54 41 55 41 56 41 57 48 8D A8 F8 FD FF FF 48 81 EC D0 02 00 00");
    uintptr_t addr_talk_env  = aob::ScanText("48 8B C4 48 89 58 20 55 56 57 41 54 41 55 41 56 41 57 48 8D A8 F8 F7 FF FF 48 81 EC D0 08 00 00");
    uintptr_t addr_evt_talk  = aob::ScanText("48 89 5C 24 08 57 48 83 EC 20 8B FA 44 8B CA 33 D2 41 B8 FB 01 00 00 48 8B D9 E8 ?? ?? ?? ?? 4C 8B C0 48 85 C0 75 36 44 8B CF 44 8D 40 21");
    uintptr_t addr_get_msg   = 0;
    if (addr_evt_talk) {
        // Resolve FD4MsgRepository::GetMsg from the CALL site inside GetEventTextForTalk
        // so it works reliably even if another module already hooked GetMsg's prologue.
        addr_get_msg = aob::ResolveRip(addr_evt_talk + 0x1A, 1, 5);
    }
    if (!addr_get_msg) {
        addr_get_msg = aob::ScanText("3B 51 10 73 29 44 3B 41 14 73 23 48 8B 41 08 8B D2 48 8B 0C D0 48 85 C9 74 14 41 8B C0 48 8B 0C");
    }
    uintptr_t addr_msg_repo  = aob::ScanText("BA AE 00 00 00 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? 8B D3 E8 ?? ?? ?? ?? 48 8B F8");
    uintptr_t addr_add_tl    = aob::ScanText("48 89 5C 24 10 55 56 57 48 83 EC 20 48 8B EA 48 8B F1 C7 41 08 FF FF FF FF 48 8B 39 48 85 FF 74");
    uintptr_t addr_clr_tl    = aob::ScanText("48 89 5C 24 10 48 89 6C 24 18 48 89 74 24 20 57 48 83 EC 20 48 8B F9 48 8B 09 48 85 C9 74 5A 48");
    uintptr_t addr_show_tl   = aob::ScanText("48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 40 48 8B 05 ?? ?? ?? ?? 41 0F B6 F1 41 0F B6 E8");
    uintptr_t addr_chk_menu  = aob::ScanText("48 89 5C 24 08 57 48 83 EC 30 0F 10 01 48 8B F9 8B DA 48 8D 4C 24 20 0F 29 44 24 20 E8");
    uintptr_t addr_set_ef_cs = aob::ScanText("48 8B 0D ?? ?? ?? ?? 44 0F B6 C7 48 8D 55 94 E8 ?? ?? ?? ?? E9");

    auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto rva = [base](uintptr_t a) { return a ? static_cast<unsigned long long>(a - base) : 0ULL; };
    Log("[TalkEntry] TalkEvent::invoke=0x%llX TalkEnv::invoke=0x%llX GetEvtTalk=0x%llX GetMsg=0x%llX AddTL=0x%llX ClrTL=0x%llX ShowTL=0x%llX ChkMenu=0x%llX",
        rva(addr_talk_evt), rva(addr_talk_env), rva(addr_evt_talk), rva(addr_get_msg), rva(addr_add_tl), rva(addr_clr_tl), rva(addr_show_tl), rva(addr_chk_menu));

    if (addr_get_msg)  g_fnGetMsgRaw        = reinterpret_cast<FnMsgRepoGetMsg>(addr_get_msg);
    if (addr_msg_repo) {
        g_csMsgRepoPtr = reinterpret_cast<uintptr_t*>(aob::ResolveRip(addr_msg_repo + 17, 3, 7));
        Log("[TalkEntry] CSMsgRepositoryImp* = 0x%llX (RVA 0x%llX)",
            static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(g_csMsgRepoPtr)),
            rva(reinterpret_cast<uintptr_t>(g_csMsgRepoPtr)));
    }
    if (addr_add_tl)   g_fnAddTalkListEntry = reinterpret_cast<FnAddTalkListEntry>(addr_add_tl);
    if (addr_clr_tl)   g_fnClearTalkList    = reinterpret_cast<FnClearTalkList>(addr_clr_tl);
    if (addr_show_tl) {
        g_fnShowTalkListMenu = reinterpret_cast<FnShowTalkListMenu>(addr_show_tl);
        g_csMenuManPtr = reinterpret_cast<uintptr_t*>(aob::ResolveRip(addr_show_tl + 0x14, 3, 7));
        Log("[TalkEntry] CSMenuManImp* = 0x%llX (RVA 0x%llX)",
            static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(g_csMenuManPtr)),
            rva(reinterpret_cast<uintptr_t>(g_csMenuManPtr)));
    }
    if (addr_chk_menu) g_fnCheckMenuOpen = reinterpret_cast<FnCheckMenuOpen>(addr_chk_menu);
    if (addr_set_ef_cs) {
        g_eventFlagManPtr = reinterpret_cast<uintptr_t*>(aob::ResolveRip(addr_set_ef_cs, 3, 7));
        g_fnSetEventFlag = reinterpret_cast<FnSetEventFlagSimple>(aob::ResolveRip(addr_set_ef_cs + 0x0F, 1, 5));
        Log("[TalkEntry] EventFlagMan* = 0x%llX SetEventFlag = 0x%llX",
            rva(reinterpret_cast<uintptr_t>(g_eventFlagManPtr)),
            rva(reinterpret_cast<uintptr_t>(g_fnSetEventFlag)));
    }

    bool ok = false;
    if (addr_evt_talk) {
        MH_STATUS st = MH_CreateHook(reinterpret_cast<LPVOID>(addr_evt_talk),
                                     reinterpret_cast<LPVOID>(&Hook_GetEventTextForTalk),
                                     reinterpret_cast<LPVOID*>(&g_origGetEventTalk));
        if (st == MH_OK && MH_EnableHook(reinterpret_cast<LPVOID>(addr_evt_talk)) == MH_OK) {
            Log("[TalkEntry] Enabled Hook: CSMsgRepositoryImp::GetEventTextForTalk");
            ok = true;
        }
    }
    if (addr_get_msg) {
        MH_STATUS st = MH_CreateHook(reinterpret_cast<LPVOID>(addr_get_msg),
                                     reinterpret_cast<LPVOID>(&Hook_FD4MsgRepository_GetMsg),
                                     reinterpret_cast<LPVOID*>(&g_origGetMsg));
        if (st == MH_OK && MH_EnableHook(reinterpret_cast<LPVOID>(addr_get_msg)) == MH_OK) {
            Log("[TalkEntry] Enabled Hook: FD4MsgRepository::GetMsg");
            ok = true;
        } else {
            Log("[TalkEntry] Note: FD4MsgRepository::GetMsg hook status=%d (fallback direct call active)", static_cast<int>(st));
        }
    }
    if (addr_talk_evt) {
        if (MH_CreateHook(reinterpret_cast<LPVOID>(addr_talk_evt),
                          reinterpret_cast<LPVOID>(&Hook_CSEzStateTalkEvent_Invoke),
                          reinterpret_cast<LPVOID*>(&g_origTalkEventInvoke)) == MH_OK &&
            MH_EnableHook(reinterpret_cast<LPVOID>(addr_talk_evt)) == MH_OK) {
            Log("[TalkEntry] Enabled Hook: CSEzStateTalkEvent::invoke");
        }
    }
    if (addr_talk_env) {
        if (MH_CreateHook(reinterpret_cast<LPVOID>(addr_talk_env),
                          reinterpret_cast<LPVOID>(&Hook_CSEzStateTalkEnv_Invoke),
                          reinterpret_cast<LPVOID*>(&g_origTalkEnvInvoke)) == MH_OK &&
            MH_EnableHook(reinterpret_cast<LPVOID>(addr_talk_env)) == MH_OK) {
            Log("[TalkEntry] Enabled Hook: CSEzStateTalkEnv::invoke");
        }
    }

    return ok;
}

inline void* ResolveMsgRepoInstance() {
    void* repo = g_msgRepoInstance.load(std::memory_order_acquire);
    if (repo && aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(repo))) return repo;
    if (g_csMsgRepoPtr && aob::IsValidUserPtr(reinterpret_cast<uintptr_t>(g_csMsgRepoPtr))) {
        uintptr_t inst = *g_csMsgRepoPtr;
        if (aob::IsValidUserPtr(inst)) {
            g_msgRepoInstance.store(reinterpret_cast<void*>(inst), std::memory_order_release);
            return reinterpret_cast<void*>(inst);
        }
    }
    return nullptr;
}

} // namespace talk_entry

inline const wchar_t* LookupGameMsg(uint32_t fmg_id_dlc, uint32_t fmg_id_base, int32_t msg_id) {
    void* repo = talk_entry::ResolveMsgRepoInstance();
    auto fn = talk_entry::g_origGetMsg ? talk_entry::g_origGetMsg : talk_entry::g_fnGetMsgRaw;
    if (!repo || !fn) return nullptr;
    if (fmg_id_dlc > 0) {
        const wchar_t* s = fn(repo, 0, fmg_id_dlc, msg_id);
        if (s && s[0] != L'\0') return s;
    }
    if (fmg_id_base > 0) {
        const wchar_t* s = fn(repo, 0, fmg_id_base, msg_id);
        if (s && s[0] != L'\0') return s;
    }
    return nullptr;
}

} // namespace mod
