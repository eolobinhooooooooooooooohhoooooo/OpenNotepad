#pragma once

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace onp {

enum class Encoding {
    Utf8,
    Utf8Bom,
    Utf16LE,
    Utf16BE,
    Windows1252
};
enum class LineEnding {
    CrLf,
    Lf,
    Cr
};

class LegacyEncodingRequired : public std::runtime_error {
  public:
    LegacyEncodingRequired() : std::runtime_error("This file is not valid UTF-8.") {}
};

struct Document {
    std::filesystem::path path;
    std::wstring text;
    Encoding encoding = Encoding::Utf8;
    LineEnding lineEnding = LineEnding::CrLf;
    bool mixedEndings = false;
    std::vector<unsigned char> originalBytes;

    static Document decode(const std::vector<unsigned char> &bytes, bool allowLegacy = false);
    static Document open(const std::filesystem::path &path, bool allowLegacy = false);
    std::vector<unsigned char> encode(const std::wstring &updatedText) const;
    void save(const std::filesystem::path &target, const std::wstring &updatedText,
              bool overwriteExternalChange = false);
    bool changedOnDisk() const;
};

constexpr size_t maxFileBytes = 64 * 1024 * 1024;
std::wstring normalizeNewlines(const std::wstring &text);
std::wstring windowsNewlines(const std::wstring &text);
const wchar_t *encodingName(Encoding encoding);
const wchar_t *lineEndingName(LineEnding ending);

} // namespace onp
