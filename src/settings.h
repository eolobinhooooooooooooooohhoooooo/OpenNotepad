#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace onp {

struct RecentFile {
    std::filesystem::path path;
    long position = 0;
};

struct Settings {
    static constexpr int defaultFontSize = 12;
    std::wstring font = L"Segoe UI";
    int fontSize = defaultFontSize;
    int lineHeight = 120;
    bool autoSave = true;
    bool wrap = true;
    int windowWidth = 1100;
    int windowHeight = 780;
    std::vector<RecentFile> recent;

    static std::filesystem::path dataDirectory();

    static Settings load();
    bool save() const;
    void remember(const std::filesystem::path &path, long position);
    long positionFor(const std::filesystem::path &path) const;
};

} // namespace onp
