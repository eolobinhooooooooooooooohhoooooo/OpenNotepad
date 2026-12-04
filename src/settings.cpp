#include "settings.h"

#include <objbase.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <utility>

namespace onp {
namespace {

struct SettingsWriteLock {
    HANDLE mutex = nullptr;
    bool acquired = false;

    explicit SettingsWriteLock(const std::filesystem::path &file) {
        std::uint64_t hash = 14695981039346656037ULL;
        for (auto character : file.lexically_normal().wstring()) {
            if (character >= L'A' && character <= L'Z')
                character += L'a' - L'A';
            hash ^= static_cast<std::uint16_t>(character);
            hash *= 1099511628211ULL;
        }
        const auto name = L"Local\\OpenNotepad.Settings." + std::to_wstring(hash);
        mutex = CreateMutexW(nullptr, FALSE, name.c_str());
        if (mutex) {
            const auto result = WaitForSingleObject(mutex, 5000);
            acquired = result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;
        }
    }

    ~SettingsWriteLock() {
        if (acquired)
            ReleaseMutex(mutex);
        if (mutex)
            CloseHandle(mutex);
    }
};

std::wstring value(const std::filesystem::path &file, const wchar_t *section, const wchar_t *key,
                   const wchar_t *fallback = L"") {
    std::wstring buffer(32768, L'\0');
    const auto length = GetPrivateProfileStringW(section, key, fallback, buffer.data(),
                                                 static_cast<DWORD>(buffer.size()), file.c_str());
    buffer.resize(length);
    return buffer;
}

int number(const std::filesystem::path &file, const wchar_t *key, int fallback, int low, int high) {
    const auto n = static_cast<int>(GetPrivateProfileIntW(L"Appearance", key, fallback, file.c_str()));
    return std::clamp(n, low, high);
}

int CALLBACK collectFont(const LOGFONTW *font, const TEXTMETRICW *, DWORD, LPARAM data) {
    if (font->lfFaceName[0] && font->lfFaceName[0] != L'@')
        reinterpret_cast<std::vector<std::wstring> *>(data)->emplace_back(font->lfFaceName);
    return 1;
}

} // namespace

std::filesystem::path Settings::dataDirectory() {
    const DWORD needed = GetEnvironmentVariableW(L"OPENNOTEPAD_DATA_DIR", nullptr, 0);
    if (needed > 1) {
        std::wstring value(needed, L'\0');
        const auto copied = GetEnvironmentVariableW(L"OPENNOTEPAD_DATA_DIR", value.data(), needed);
        if (copied && copied < needed) {
            value.resize(copied);
            return std::filesystem::absolute(value);
        }
    }
    PWSTR folder = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &folder))) {
        return std::filesystem::temp_directory_path() / L"OpenNotepad";
    }
    const auto path = std::filesystem::path(folder) / L"OpenNotepad";
    CoTaskMemFree(folder);
    return path;
}

bool Settings::hasDefaultAssociation() {
    const auto associations = fileAssociations();
    return std::any_of(associations.begin(), associations.end(),
                       [](const auto &association) { return association.isDefault; });
}

std::vector<FileAssociation> Settings::fileAssociations() {
    using Advice = AssociationAdvice;
    std::vector<FileAssociation> associations{{L".txt", L"Plain text", Advice::Recommended, {}},
                                              {L".text", L"Plain text", Advice::Recommended, {}},
                                              {L".log", L"Text logs", Advice::Recommended, {}},
                                              {L".md", L"Markdown source", Advice::Recommended, {}},
                                              {L".markdown", L"Markdown source", Advice::Recommended, {}},
                                              {L".ini", L"Application settings", Advice::Optional, {}},
                                              {L".cfg", L"Configuration", Advice::Optional, {}},
                                              {L".conf", L"Configuration", Advice::Optional, {}},
                                              {L".json", L"Structured text", Advice::Optional, {}},
                                              {L".xml", L"Structured text", Advice::Optional, {}},
                                              {L".yaml", L"Configuration", Advice::Optional, {}},
                                              {L".yml", L"Configuration", Advice::Optional, {}},
                                              {L".csv", L"Prefer a spreadsheet", Advice::Spreadsheet, {}},
                                              {L".tsv", L"Prefer a spreadsheet", Advice::Spreadsheet, {}}};
    for (auto &association : associations) {
        std::array<wchar_t, 256> progId{};
        DWORD size = static_cast<DWORD>(progId.size());
        const bool configured =
            SUCCEEDED(AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_PROGID, association.extension, nullptr,
                                        progId.data(), &size)) &&
            progId[0];
        if (configured) {
            association.currentProgId = progId.data();
            association.isDefault = _wcsicmp(progId.data(), L"OpenNotepad.Text") == 0 ||
                                    _wcsicmp(progId.data(), L"Applications\\OpenNotepad.exe") == 0;
        }
        std::array<wchar_t, 512> name{};
        size = static_cast<DWORD>(name.size());
        if (SUCCEEDED(AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_FRIENDLYAPPNAME, association.extension, nullptr,
                                        name.data(), &size)) &&
            name[0])
            association.currentApp = name.data();
        else
            association.currentApp = association.isDefault ? L"OpenNotepad"
                                     : configured          ? L"Another app"
                                                           : L"Not configured";
    }
    return associations;
}

std::vector<std::wstring> Settings::fontNames() {
    std::vector<std::wstring> names;
    LOGFONTW query{};
    query.lfCharSet = DEFAULT_CHARSET;
    if (const auto dc = GetDC(nullptr)) {
        EnumFontFamiliesExW(dc, &query, collectFont, reinterpret_cast<LPARAM>(&names), 0);
        ReleaseDC(nullptr, dc);
    }
    std::sort(names.begin(), names.end(),
              [](const auto &left, const auto &right) { return _wcsicmp(left.c_str(), right.c_str()) < 0; });
    names.erase(std::unique(names.begin(), names.end(),
                            [](const auto &left, const auto &right) {
                                return _wcsicmp(left.c_str(), right.c_str()) == 0;
                            }),
                names.end());
    if (names.empty())
        names.emplace_back(L"Segoe UI");
    return names;
}

Settings Settings::load() {
    Settings settings;
    const auto file = dataDirectory() / L"settings.ini";
    if (file.empty()) {
        return settings;
    }
    settings.font = value(file, L"Appearance", L"Font", L"Segoe UI");
    const auto fonts = fontNames();
    const auto selected = std::find_if(fonts.begin(), fonts.end(), [&](const auto &name) {
        return _wcsicmp(name.c_str(), settings.font.c_str()) == 0;
    });
    settings.font = selected != fonts.end() ? *selected : L"Segoe UI";
    settings.fontSize = number(file, L"FontSize", settings.fontSize, 10, 48);
    settings.lineHeight = number(file, L"LineHeight", settings.lineHeight, 100, 200);
    if (!value(file, L"Appearance", L"PageWidth").empty()) {
        if (settings.fontSize == 17)
            settings.fontSize = Settings::defaultFontSize;
        if (settings.lineHeight == 150)
            settings.lineHeight = 120;
    }
    settings.wrap = number(file, L"Wrap", 1, 0, 1) != 0;
    settings.smoothScroll = number(file, L"SmoothScroll", 1, 0, 1) != 0;
    settings.autoSave = number(file, L"AutoSave", 1, 0, 1) != 0;
    settings.defaultPromptShown =
        GetPrivateProfileIntW(L"Application", L"DefaultPromptShown", 0, file.c_str()) != 0;
    settings.historyGeneration_ = value(file, L"Application", L"HistoryGeneration");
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
    settings.baseline_ = std::make_shared<Settings>(settings);
    return settings;
}

bool Settings::save() {
    try {
        const auto file = dataDirectory() / L"settings.ini";
        SettingsWriteLock lock(file);
        if (!lock.acquired)
            return false;
        std::filesystem::create_directories(file.parent_path());
        const auto latest = load();
        Settings merged = *this;
        // A window may only replace preferences it changed since loading/saving them.
        const auto merge = [&](auto member) {
            if (baseline_ && (this->*member) == (baseline_.get()->*member))
                merged.*member = latest.*member;
        };
        merge(&Settings::font);
        merge(&Settings::fontSize);
        merge(&Settings::lineHeight);
        merge(&Settings::wrap);
        merge(&Settings::smoothScroll);
        merge(&Settings::autoSave);
        merge(&Settings::windowWidth);
        merge(&Settings::windowHeight);
        merged.defaultPromptShown = defaultPromptShown || latest.defaultPromptShown;
        merged.historyGeneration_ = latest.historyGeneration_;

        GUID id{};
        wchar_t name[40]{};
        if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, name, 40))
            return false;
        const bool cleared = historyCleared_ || (baseline_ && !baseline_->recent.empty() && recent.empty());
        if (cleared) {
            merged.historyGeneration_ = name;
        } else if (baseline_) {
            merged.recent = latest.recent;
            // A clear in another window invalidates all stale history, including close-time positions.
            if (historyGeneration_ == latest.historyGeneration_) {
                for (size_t i = recent.size(); i > 0; --i) {
                    const auto &item = recent[i - 1];
                    const auto previous = std::find_if(
                        baseline_->recent.begin(), baseline_->recent.end(), [&](const auto &entry) {
                            return _wcsicmp(entry.path.c_str(), item.path.c_str()) == 0;
                        });
                    if (previous == baseline_->recent.end() || previous->position != item.position ||
                        static_cast<size_t>(previous - baseline_->recent.begin()) > i - 1)
                        merged.remember(item.path, item.position);
                }
            }
        }
        merged.historyCleared_ = false;
        merged.baseline_.reset();
        auto nextBaseline = std::make_shared<Settings>(merged);
        std::wstring text = L"[Application]\r\nDefaultPromptShown=" +
                            std::to_wstring(merged.defaultPromptShown ? 1 : 0) + L"\r\nHistoryGeneration=" +
                            merged.historyGeneration_ + L"\r\n[Appearance]\r\nFont=" + merged.font + L"\r\n";
        const auto append = [&](const wchar_t *key, int value) {
            text += std::wstring(key) + L"=" + std::to_wstring(value) + L"\r\n";
        };
        append(L"FontSize", merged.fontSize);
        append(L"LineHeight", merged.lineHeight);
        append(L"Wrap", merged.wrap ? 1 : 0);
        append(L"SmoothScroll", merged.smoothScroll ? 1 : 0);
        append(L"AutoSave", merged.autoSave ? 1 : 0);
        append(L"WindowWidth", merged.windowWidth);
        append(L"WindowHeight", merged.windowHeight);
        text += L"[Recent]\r\n";
        for (size_t i = 0; i < merged.recent.size(); ++i)
            text += std::to_wstring(i) + L"=\"" + merged.recent[i].path.wstring() + L"\"\r\n";
        text += L"[Position]\r\n";
        for (size_t i = 0; i < merged.recent.size(); ++i)
            text += std::to_wstring(i) + L"=" + std::to_wstring(merged.recent[i].position) + L"\r\n";
        auto temporary = file;
        temporary += std::wstring(name) + L".tmp";
        const HANDLE handle = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                          FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
            return false;
        const unsigned char bom[]{0xFF, 0xFE};
        const auto size = static_cast<DWORD>(text.size() * sizeof(wchar_t));
        DWORD written = 0;
        const bool complete = WriteFile(handle, bom, sizeof(bom), &written, nullptr) &&
                              written == sizeof(bom) &&
                              WriteFile(handle, text.data(), size, &written, nullptr) && written == size &&
                              FlushFileBuffers(handle);
        CloseHandle(handle);
        if (!complete) {
            DeleteFileW(temporary.c_str());
            return false;
        }
        WritePrivateProfileStringW(nullptr, nullptr, nullptr, file.c_str());
        const bool exists = GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES;
        const bool replaced =
            exists ? ReplaceFileW(file.c_str(), temporary.c_str(), nullptr, 0, nullptr, nullptr) != FALSE
                   : MoveFileExW(temporary.c_str(), file.c_str(), MOVEFILE_WRITE_THROUGH) != FALSE;
        if (!replaced)
            DeleteFileW(temporary.c_str());
        WritePrivateProfileStringW(nullptr, nullptr, nullptr, file.c_str());
        if (replaced) {
            *this = std::move(merged);
            baseline_ = std::move(nextBaseline);
        }
        return replaced;
    } catch (const std::exception &) {
        return false;
    }
}

void Settings::clearHistory() {
    recent.clear();
    historyCleared_ = true;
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
