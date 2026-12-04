#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace onp {

struct RecentFile {
    std::filesystem::path path;
    long position = 0;
};

enum class AssociationAdvice {
    Recommended,
    Optional,
    Spreadsheet
};

struct FileAssociation {
    const wchar_t *extension;
    const wchar_t *description;
    AssociationAdvice advice;
    std::wstring currentApp;
    std::wstring currentProgId;
    bool isDefault = false;
};

struct Settings {
    static constexpr int defaultFontSize = 12;
    std::wstring font = L"Segoe UI";
    int fontSize = defaultFontSize;
    int lineHeight = 120;
    bool autoSave = true;
    bool defaultPromptShown = false;
    bool wrap = true;
    bool smoothScroll = true;
    int windowWidth = 1100;
    int windowHeight = 780;
    std::vector<RecentFile> recent;

    static std::filesystem::path dataDirectory();
    static bool hasDefaultAssociation();
    static std::vector<FileAssociation> fileAssociations();
    static std::vector<std::wstring> fontNames();

    static Settings load();
    bool save();
    void clearHistory();
    void remember(const std::filesystem::path &path, long position);
    long positionFor(const std::filesystem::path &path) const;

  private:
    std::shared_ptr<const Settings> baseline_;
    std::wstring historyGeneration_;
    bool historyCleared_ = false;
};

} // namespace onp
