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
    std::wstring font = L"Segoe UI";
    int fontSize = 17;
    int lineHeight = 150;
    int pageWidth = 860;
    int margin = 48;
    bool wrap = true;
    int windowWidth = 1100;
    int windowHeight = 780;
    std::vector<RecentFile> recent;

    static Settings load();
    bool save() const;
    void remember(const std::filesystem::path &path, long position);
    long positionFor(const std::filesystem::path &path) const;
};

} // namespace onp
