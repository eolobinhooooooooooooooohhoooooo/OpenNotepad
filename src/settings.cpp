#include "settings.h"

#include <shlobj.h>
#include <windows.h>

#include <algorithm>
#include <array>

namespace onp {
namespace {

std::wstring value(const std::filesystem::path &file, const wchar_t *section, const wchar_t *key,
                   const wchar_t *fallback = L"") {
    std::array<wchar_t, 32768> buffer{};
    GetPrivateProfileStringW(section, key, fallback, buffer.data(), static_cast<DWORD>(buffer.size()),
                             file.c_str());
    return buffer.data();
}

int number(const std::filesystem::path &file, const wchar_t *key, int fallback, int low, int high) {
    const auto n = static_cast<int>(GetPrivateProfileIntW(L"Appearance", key, fallback, file.c_str()));
    return std::clamp(n, low, high);
}

} // namespace

std::filesystem::path Settings::dataDirectory() {
    const DWORD needed = GetEnvironmentVariableW(L"OPENNOTEPAD_DATA_DIR", nullptr, 0);
    if (needed > 1) {
        std::wstring value(needed, L'\0');
        GetEnvironmentVariableW(L"OPENNOTEPAD_DATA_DIR", value.data(), needed);
        value.resize(needed - 1);
        return value;
    }
    PWSTR folder = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &folder))) {
        return std::filesystem::temp_directory_path() / L"OpenNotepad";
    }
    const auto path = std::filesystem::path(folder) / L"OpenNotepad";
    CoTaskMemFree(folder);
    return path;
}

Settings Settings::load() {
    Settings settings;
    const auto file = dataDirectory() / L"settings.ini";
    if (file.empty()) {
        return settings;
    }
    settings.font = value(file, L"Appearance", L"Font", L"Segoe UI");
    if (settings.font != L"Segoe UI" && settings.font != L"Georgia" && settings.font != L"Cambria") {
        settings.font = L"Segoe UI";
    }
    settings.fontSize = number(file, L"FontSize", settings.fontSize, 10, 48);
    settings.lineHeight = number(file, L"LineHeight", settings.lineHeight, 100, 200);
    if (!value(file, L"Appearance", L"PageWidth").empty()) {
        if (settings.fontSize == 17)
            settings.fontSize = Settings::defaultFontSize;
        if (settings.lineHeight == 150)
            settings.lineHeight = 120;
    }
    settings.wrap = number(file, L"Wrap", 1, 0, 1) != 0;
    settings.autoSave = number(file, L"AutoSave", 1, 0, 1) != 0;
    settings.windowWidth = number(file, L"WindowWidth", 1100, 480, 2400);
    settings.windowHeight = number(file, L"WindowHeight", 780, 320, 1800);
    for (int i = 0; i < 8; ++i) {
        const auto key = std::to_wstring(i);
        const auto path = value(file, L"Recent", key.c_str());
        if (!path.empty()) {
            const int pos =
                static_cast<int>(GetPrivateProfileIntW(L"Position", key.c_str(), 0, file.c_str()));
            settings.recent.push_back({path, std::max(0, pos)});
        }
    }
    return settings;
}

bool Settings::save() const {
    const auto file = dataDirectory() / L"settings.ini";
    if (file.empty()) {
        return false;
    }
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    if (error) {
        return false;
    }
    if (!std::filesystem::exists(file)) {
        const HANDLE handle =
            CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            return false;
        }
        const unsigned char bom[] = {0xFF, 0xFE};
        DWORD written = 0;
        const bool ok = WriteFile(handle, bom, sizeof(bom), &written, nullptr) && written == sizeof(bom);
        CloseHandle(handle);
        if (!ok) {
            return false;
        }
    }
    bool ok = true;
    const auto write = [&](const wchar_t *key, int n) {
        ok = WritePrivateProfileStringW(L"Appearance", key, std::to_wstring(n).c_str(), file.c_str()) && ok;
    };
    ok = WritePrivateProfileStringW(L"Appearance", L"Font", font.c_str(), file.c_str()) && ok;
    write(L"FontSize", fontSize);
    write(L"LineHeight", lineHeight);
    ok = WritePrivateProfileStringW(L"Appearance", L"PageWidth", nullptr, file.c_str()) && ok;
    ok = WritePrivateProfileStringW(L"Appearance", L"Margin", nullptr, file.c_str()) && ok;
    write(L"Wrap", wrap ? 1 : 0);
    write(L"AutoSave", autoSave ? 1 : 0);
    write(L"WindowWidth", windowWidth);
    write(L"WindowHeight", windowHeight);
    ok = WritePrivateProfileStringW(L"Recent", nullptr, nullptr, file.c_str()) && ok;
    ok = WritePrivateProfileStringW(L"Position", nullptr, nullptr, file.c_str()) && ok;
    for (size_t i = 0; i < recent.size(); ++i) {
        const auto key = std::to_wstring(i);
        ok = WritePrivateProfileStringW(L"Recent", key.c_str(), recent[i].path.c_str(), file.c_str()) && ok;
        ok = WritePrivateProfileStringW(L"Position", key.c_str(), std::to_wstring(recent[i].position).c_str(),
                                        file.c_str()) &&
             ok;
    }
    return ok;
}

void Settings::remember(const std::filesystem::path &path, long position) {
    if (path.empty()) {
        return;
    }
    recent.erase(std::remove_if(
                     recent.begin(), recent.end(),
                     [&](const RecentFile &item) { return _wcsicmp(item.path.c_str(), path.c_str()) == 0; }),
                 recent.end());
    recent.insert(recent.begin(), {path, std::max(0L, position)});
    if (recent.size() > 8) {
        recent.resize(8);
    }
}

long Settings::positionFor(const std::filesystem::path &path) const {
    for (const auto &item : recent) {
        if (_wcsicmp(item.path.c_str(), path.c_str()) == 0) {
            return item.position;
        }
    }
    return 0;
}

} // namespace onp
