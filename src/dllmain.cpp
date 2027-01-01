#include <windows.h>
#include <filesystem>
#include <fstream>
#include <string>

#include "hooks.hpp"

namespace {

HMODULE g_self_module = nullptr;

void InitSharedChannelPaths() {
    wchar_t local_app[MAX_PATH] = {};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", local_app, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        std::filesystem::path shared = std::filesystem::path(local_app) / L"NRDiscoveryOverhaul";
        std::error_code ec;
        std::filesystem::create_directories(shared, ec);
        mod::g_shared_dir = shared.wstring();
        mod::g_shared_state_path = (shared / L"live_state.json").wstring();
        mod::g_shared_cmd_path = (shared / L"cmd.txt").wstring();
        mod::g_active_dir_ptr_path = (shared / L"active_dir.txt").wstring();
    }
}

std::filesystem::path ResolveDataDirectory(const std::filesystem::path& dll_dir) {
    // 1. Portable mode: if nr_discovery_overhaul.toml sits right next to the DLL, use dll_dir
    if (std::filesystem::exists(dll_dir / L"nr_discovery_overhaul.toml")) {
        mod::g_has_sibling_toml = true;
        return dll_dir;
    }

    // 2. Managed-launcher fallback: check %LOCALAPPDATA%\NRDiscoveryOverhaul\active_dir.txt
    mod::g_has_sibling_toml = false;
    FILETIME ft{};
    if (mod::QueryFileWriteTime(mod::g_active_dir_ptr_path, ft)) {
        mod::g_active_ptr_mtime = ft;
        mod::g_active_ptr_has_mtime = true;
    }
    std::filesystem::path active_dir;
    if (mod::ReadActiveDirPtr(active_dir)) {
        return active_dir;
    }

    // 3. Standalone DLL fallback: persist under %LOCALAPPDATA%\NRDiscoveryOverhaul if available
    if (!mod::g_shared_dir.empty()) {
        return std::filesystem::path(mod::g_shared_dir);
    }

    // 4. Default back to dll_dir
    return dll_dir;
}

DWORD WINAPI InitThread(LPVOID) {
    wchar_t mod_path[MAX_PATH] = {};
    GetModuleFileNameW(g_self_module, mod_path, MAX_PATH);
    std::filesystem::path dll_path(mod_path);
    std::filesystem::path dll_dir = dll_path.parent_path();

    InitSharedChannelPaths();
    std::filesystem::path data_dir = ResolveDataDirectory(dll_dir);

    mod::g_dll_dir = dll_dir.wstring();
    mod::g_data_dir = data_dir.wstring();
    mod::g_cfg_path = (data_dir / L"nr_discovery_overhaul.toml").wstring();
    mod::g_state_path = (data_dir / L"nr_discovery_overhaul_state.json").wstring();
    mod::g_cmd_path = (data_dir / L"nr_discovery_overhaul_cmd.txt").wstring();
    std::filesystem::path log_path = data_dir / L"nr_discovery_overhaul.log";

    {
        std::lock_guard<std::mutex> lock(mod::g_log_mtx);
        mod::g_log_file.open(log_path, std::ios::out | std::ios::trunc);
    }

    mod::Log("============================================================");
    mod::Log("NR Discovery Overhaul starting...");
    mod::Log("============================================================");

    mod::ReloadConfig("startup");

    if (mod::InitHooks()) {
        mod::g_hooks_ready.store(true);
        mod::Log("[Init] All hooks initialized successfully.");
        mod::Log("[Init] UI live telemetry & dynamic reconnect channel active.");
        mod::WriteLiveStateSnapshot();
        mod::RunBackgroundLoop();
    } else {
        mod::Log("[Init] Initialization failed; hooks inactive.");
        mod::WriteLiveStateSnapshot();
    }

    return 0;
}

} // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self_module = hModule;
        DisableThreadLibraryCalls(hModule);
        HANDLE th = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
        if (th) CloseHandle(th);
    } else if (reason == DLL_PROCESS_DETACH) {
        mod::g_running.store(false);
        mod::overlay::ShutdownOverlay();
        if (!mod::g_state_path.empty()) {
            DeleteFileW(mod::g_state_path.c_str());
        }
        if (!mod::g_shared_state_path.empty()) {
            DeleteFileW(mod::g_shared_state_path.c_str());
        }
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();
    }
    return TRUE;
}
