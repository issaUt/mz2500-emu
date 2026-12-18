#pragma once

#include "windows/windows_serial.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <shellapi.h>
#include <shlobj.h>

namespace com0com_listener {

inline constexpr char endpoint[] = "MZ2500EMU";

inline std::filesystem::path setup_path()
{
    HKEY service{};
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\com0com",
            0, KEY_QUERY_VALUE, &service) != ERROR_SUCCESS) return {};
    RegCloseKey(service);

    // Use the installed copy in Program Files, including a 32-bit installation.
    for (const int folder : {CSIDL_PROGRAM_FILES, CSIDL_PROGRAM_FILESX86}) {
        wchar_t directory[MAX_PATH]{};
        if (FAILED(SHGetFolderPathW(nullptr, folder, nullptr, SHGFP_TYPE_CURRENT, directory))) continue;
        auto path = std::filesystem::path(directory) / L"com0com" / L"setupc.exe";
        std::error_code error;
        if (std::filesystem::is_regular_file(path, error)) return path;
    }
    return {};
}

inline std::string parameter(std::string_view fields, std::string_view key)
{
    while (!fields.empty()) {
        const auto next = fields.find(',');
        const auto field = fields.substr(0, next);
        if (field.substr(0, key.size()) == key) return std::string(field.substr(key.size()));
        if (next == std::string_view::npos) break;
        fields.remove_prefix(next + 1);
    }
    return {};
}

inline std::string peer_port(std::istream& listing)
{
    struct Port { std::string id, name, real_name, plug_in; };
    std::vector<Port> ports;
    for (std::string line; std::getline(listing, line);) {
        std::istringstream row(line);
        std::string id, fields;
        if (!(row >> id >> fields) || id.size() < 5 ||
            (id.compare(0, 4, "CNCA") && id.compare(0, 4, "CNCB")) ||
            !std::all_of(id.begin() + 4, id.end(), [](char ch) { return ch >= '0' && ch <= '9'; })) continue;
        ports.push_back({id, parameter(fields, "PortName="), parameter(fields, "RealPortName="),
            parameter(fields, "PlugInMode=")});
    }
    for (const auto& port : ports) {
        if (port.name != endpoint) continue;
        auto peer_id = port.id;
        peer_id[3] = peer_id[3] == 'A' ? 'B' : 'A';
        for (const auto& peer : ports) {
            if (peer.id != peer_id || peer.plug_in != "yes") continue;
            const auto& name = peer.name == "COM#" ? peer.real_name : peer.name;
            if (WindowsSerial::port_name(name)) return name;
        }
    }
    return {};
}

// Use the driver's registered devices to recover the existing pair without setupc.
inline std::string registered_peer()
{
    constexpr auto service = L"SYSTEM\\CurrentControlSet\\Services\\com0com";
    const std::wstring devices = std::wstring(service) + L"\\Enum";
    DWORD count = 0, count_size = sizeof(count);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, devices.c_str(), L"Count", RRF_RT_REG_DWORD,
            nullptr, &count, &count_size) != ERROR_SUCCESS) return {};

    const auto read_string = [](const std::wstring& key, const wchar_t* name) {
        wchar_t value[MAX_PATH]{};
        DWORD size = sizeof(value);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), name, RRF_RT_REG_SZ,
                nullptr, value, &size) != ERROR_SUCCESS) return std::wstring{};
        return std::wstring(value);
    };
    const std::wstring parameters = std::wstring(service) + L"\\Parameters\\";
    constexpr std::wstring_view prefix = L"com0com\\port\\";
    for (DWORD index = 0; index < count; ++index) {
        const auto instance = read_string(devices, std::to_wstring(index).c_str());
        if (instance.compare(0, prefix.size(), prefix) != 0) continue;
        auto id = instance.substr(prefix.size());
        if (id.size() <= 4 || (id.compare(0, 4, L"CNCA") && id.compare(0, 4, L"CNCB"))) continue;
        if (read_string(parameters + id, L"PortName") != L"MZ2500EMU") continue;

        id[3] = id[3] == L'A' ? L'B' : L'A';
        DWORD plug_in = 0, size = sizeof(plug_in);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, (parameters + id).c_str(), L"PlugInMode",
                RRF_RT_REG_DWORD, nullptr, &plug_in, &size) != ERROR_SUCCESS || !plug_in) continue;
        auto name = read_string(parameters + id, L"PortName");
        if (name == L"COM#") {
            name = read_string(L"SYSTEM\\CurrentControlSet\\Enum\\com0com\\port\\" + id +
                L"\\Device Parameters", L"PortName");
        }
        if (name.compare(0, 3, L"COM") || name.size() <= 3 ||
            !std::all_of(name.begin() + 3, name.end(), [](wchar_t ch) { return ch >= L'0' && ch <= L'9'; })) continue;
        return std::string(name.begin(), name.end());
    }
    return {};
}

struct SetupResult {
    bool success = false;
    bool canceled = false;
    DWORD launch_error = 0, exit_code = 1;
    std::string output;
};

inline SetupResult run_setup(const std::filesystem::path& setup, std::wstring_view command, bool elevate)
{
    wchar_t temporary_directory[MAX_PATH]{}, temporary_file[MAX_PATH]{};
    const auto length = GetTempPathW(MAX_PATH, temporary_directory);
    if (!length || length >= MAX_PATH || !GetTempFileNameW(temporary_directory, L"mz2", 0, temporary_file))
        return {};
    const std::wstring arguments = std::wstring(L"--silent --output \"") + temporary_file + L"\" " + std::wstring(command);
    const auto working_directory = setup.parent_path();
    SHELLEXECUTEINFOW process{};
    process.cbSize = sizeof(process);
    process.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI;
    process.lpVerb = elevate ? L"runas" : L"open";
    process.lpFile = setup.c_str();
    process.lpParameters = arguments.c_str();
    process.lpDirectory = working_directory.c_str();
    process.nShow = SW_HIDE;
    SetupResult result;
    if (ShellExecuteExW(&process) && process.hProcess) {
        if (WaitForSingleObject(process.hProcess, 25000) == WAIT_OBJECT_0 &&
            GetExitCodeProcess(process.hProcess, &result.exit_code)) {
            std::ifstream output{std::filesystem::path(temporary_file)};
            result.output.assign(std::istreambuf_iterator<char>(output), {});
            result.success = result.exit_code == 0;
        } else {
            result.launch_error = ERROR_TIMEOUT;
        }
        CloseHandle(process.hProcess);
    } else {
        result.launch_error = GetLastError();
        result.canceled = result.launch_error == ERROR_CANCELLED;
    }
    DeleteFileW(temporary_file);
    if (!result.success && !result.canceled) {
        std::fprintf(stderr, "com0com setup failed: Windows error %lu, exit code %lu\n%s",
            result.launch_error, result.exit_code, result.output.c_str());
    }
    return result;
}

inline SetupResult list(const std::filesystem::path& setup)
{
    auto result = run_setup(setup, L"list", false);
    if (!result.success && !result.canceled) return run_setup(setup, L"list", true);
    return result;
}

inline bool visible(const std::string& port)
{
    const std::wstring name(port.begin(), port.end());
    wchar_t target[1024]{};
    return QueryDosDeviceW(name.c_str(), target, static_cast<DWORD>(std::size(target))) != 0;
}

} // namespace com0com_listener
