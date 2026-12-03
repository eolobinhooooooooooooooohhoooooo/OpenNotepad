#pragma once

#include "document.h"

#include <windows.h>

#include <optional>

namespace onp {

struct Draft {
    Document document;
    std::wstring text;
    bool formatDirty = false;
};

class DraftStore {
  public:
    DraftStore();
    explicit DraftStore(std::filesystem::path folder);
    ~DraftStore();
    DraftStore(const DraftStore &) = delete;
    DraftStore &operator=(const DraftStore &) = delete;

    std::optional<Draft> recover();
    void save(const Document &document, const std::wstring &text, bool formatDirty);
    void clear();
    void release();
    void swap(DraftStore &other) noexcept;
    const std::filesystem::path &path() const {
        return path_;
    }

  private:
    bool claim(const std::filesystem::path &path);
    std::filesystem::path folder_;
    std::filesystem::path path_;
    HANDLE lock_ = INVALID_HANDLE_VALUE;
};

} // namespace onp
