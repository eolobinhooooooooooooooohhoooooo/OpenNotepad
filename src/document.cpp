#include "document.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <utility>

namespace onp {
namespace {

class File {
  public:
    explicit File(HANDLE handle) : handle_(handle) {}
    ~File() {
        close();
    }
    void close() {
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
        }
    }
    File(const File &) = delete;
    File &operator=(const File &) = delete;
    HANDLE get() const {
        return handle_;
    }

  private:
    HANDLE handle_;
};

std::vector<unsigned char> readBytes(const std::filesystem::path &path) {
    File file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                          OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (file.get() == INVALID_HANDLE_VALUE) {
        throw std::runtime_error("The file could not be opened. Check its location and permissions.");
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file.get(), &size) || size.QuadPart < 0 || size.QuadPart > maxFileBytes) {
        throw std::runtime_error("This file is too large. OpenNotepad supports files up to 64 MB.");
    }
    std::vector<unsigned char> bytes(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    if (!bytes.empty() &&
        (!ReadFile(file.get(), bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr) ||
         read != bytes.size())) {
        throw std::runtime_error("The file could not be read completely. No changes were made.");
    }
    return bytes;
}

bool begins(const std::vector<unsigned char> &bytes, std::initializer_list<unsigned char> prefix) {
    return bytes.size() >= prefix.size() && std::equal(prefix.begin(), prefix.end(), bytes.begin());
}

bool validUtf16(const std::wstring &text) {
    for (size_t i = 0; i < text.size(); ++i) {
        const auto unit = static_cast<unsigned int>(text[i]);
        if (unit >= 0xD800 && unit <= 0xDBFF) {
            if (++i == text.size() || text[i] < 0xDC00 || text[i] > 0xDFFF) {
                return false;
            }
        } else if (unit >= 0xDC00 && unit <= 0xDFFF) {
            return false;
        }
    }
    return true;
}

std::wstring decodeMultibyte(const unsigned char *bytes, int count, UINT page, DWORD flags) {
    if (count == 0) {
        return {};
    }
    const auto source = reinterpret_cast<const char *>(bytes);
    const int length = MultiByteToWideChar(page, flags, source, count, nullptr, 0);
    if (!length) {
        throw LegacyEncodingRequired();
    }
    std::wstring text(static_cast<size_t>(length), L'\0');
    if (!MultiByteToWideChar(page, flags, source, count, text.data(), length)) {
        throw std::runtime_error("The file could not be decoded.");
    }
    return text;
}

} // namespace

std::wstring normalizeNewlines(const std::wstring &text) {
    std::wstring result;
    result.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == L'\r') {
            if (i + 1 < text.size() && text[i + 1] == L'\n') {
                ++i;
            }
            result += L'\n';
        } else {
            result += text[i];
        }
    }
    return result;
}

std::wstring windowsNewlines(const std::wstring &text) {
    std::wstring result;
    result.reserve(text.size());
    for (const auto ch : normalizeNewlines(text)) {
        if (ch == L'\n') {
            result += L'\r';
        }
        result += ch;
    }
    return result;
}

Document Document::decode(const std::vector<unsigned char> &bytes, bool allowLegacy) {
    if (bytes.size() > maxFileBytes) {
        throw std::runtime_error("This file is larger than 64 MB.");
    }
    if (begins(bytes, {0xFF, 0xFE, 0x00, 0x00}) || begins(bytes, {0x00, 0x00, 0xFE, 0xFF})) {
        throw std::runtime_error("UTF-32 is not supported. Convert this file to UTF-8 first.");
    }
    Document result;
    std::wstring decoded;
    if (begins(bytes, {0xFF, 0xFE}) || begins(bytes, {0xFE, 0xFF})) {
        result.encoding = bytes[0] == 0xFF ? Encoding::Utf16LE : Encoding::Utf16BE;
        if (bytes.size() % 2 != 0) {
            throw std::runtime_error("This UTF-16 file has an incomplete character.");
        }
        decoded.reserve((bytes.size() - 2) / 2);
        for (size_t i = 2; i < bytes.size(); i += 2) {
            const auto unit = result.encoding == Encoding::Utf16LE ? bytes[i] | (bytes[i + 1] << 8)
                                                                   : (bytes[i] << 8) | bytes[i + 1];
            decoded += static_cast<wchar_t>(unit);
        }
    } else {
        const size_t offset = begins(bytes, {0xEF, 0xBB, 0xBF}) ? 3 : 0;
        result.encoding = offset ? Encoding::Utf8Bom : Encoding::Utf8;
        try {
            decoded = decodeMultibyte(bytes.empty() ? nullptr : bytes.data() + offset,
                                      static_cast<int>(bytes.size() - offset), CP_UTF8, MB_ERR_INVALID_CHARS);
        } catch (const LegacyEncodingRequired &) {
            if (!allowLegacy || offset) {
                throw;
            }
            result.encoding = Encoding::Windows1252;
            decoded = decodeMultibyte(bytes.data(), static_cast<int>(bytes.size()), 1252, 0);
        }
    }
    if (!validUtf16(decoded)) {
        throw std::runtime_error("This file contains invalid UTF-16 characters.");
    }
    for (const auto ch : decoded) {
        if ((ch < 0x20 && ch != L'\t' && ch != L'\r' && ch != L'\n' && ch != L'\f') || ch == 0x7F) {
            throw std::runtime_error("This appears to be a binary file, not a supported text document.");
        }
    }
    std::array<size_t, 3> endings{};
    for (size_t i = 0; i < decoded.size(); ++i) {
        if (decoded[i] == L'\r') {
            if (i + 1 < decoded.size() && decoded[i + 1] == L'\n') {
                ++endings[0];
                ++i;
            } else {
                ++endings[2];
            }
        } else if (decoded[i] == L'\n') {
            ++endings[1];
        }
    }
    result.lineEnding = static_cast<LineEnding>(
        std::distance(endings.begin(), std::max_element(endings.begin(), endings.end())));
    result.mixedEndings = std::count_if(endings.begin(), endings.end(), [](size_t n) { return n > 0; }) > 1;
    result.text = normalizeNewlines(decoded);
    result.originalBytes = bytes;
    return result;
}

Document Document::open(const std::filesystem::path &path, bool allowLegacy) {
    auto result = decode(readBytes(path), allowLegacy);
    result.path = std::filesystem::absolute(path);
    return result;
}

std::vector<unsigned char> Document::encode(const std::wstring &updatedText) const {
    const auto normalized = normalizeNewlines(updatedText);
    if (!validUtf16(normalized)) {
        throw std::runtime_error("The document contains an incomplete Unicode character.");
    }
    std::wstring output;
    output.reserve(normalized.size());
    for (const auto ch : normalized) {
        if (ch == L'\n') {
            if (lineEnding == LineEnding::CrLf) {
                output += L"\r\n";
            } else {
                output += lineEnding == LineEnding::Cr ? L'\r' : L'\n';
            }
        } else {
            output += ch;
        }
    }
    std::vector<unsigned char> result;
    if (encoding == Encoding::Utf16LE || encoding == Encoding::Utf16BE) {
        const bool little = encoding == Encoding::Utf16LE;
        result = little ? std::vector<unsigned char>{0xFF, 0xFE} : std::vector<unsigned char>{0xFE, 0xFF};
        for (const auto ch : output) {
            const auto low = static_cast<unsigned char>(ch & 0xFF);
            const auto high = static_cast<unsigned char>((ch >> 8) & 0xFF);
            result.push_back(little ? low : high);
            result.push_back(little ? high : low);
        }
    } else if (!output.empty()) {
        const bool legacy = encoding == Encoding::Windows1252;
        BOOL substituted = FALSE;
        const auto flags = legacy ? WC_NO_BEST_FIT_CHARS : WC_ERR_INVALID_CHARS;
        const UINT page = legacy ? 1252 : CP_UTF8;
        const int length = WideCharToMultiByte(page, flags, output.data(), static_cast<int>(output.size()),
                                               nullptr, 0, nullptr, legacy ? &substituted : nullptr);
        if (!length || substituted) {
            throw std::runtime_error(
                "Some characters cannot be saved in this encoding. Choose UTF-8 in the File menu.");
        }
        result.resize(static_cast<size_t>(length));
        if (!WideCharToMultiByte(page, flags, output.data(), static_cast<int>(output.size()),
                                 reinterpret_cast<char *>(result.data()), length, nullptr,
                                 legacy ? &substituted : nullptr) ||
            substituted) {
            throw std::runtime_error("The document could not be encoded without losing characters.");
        }
    }
    if (encoding == Encoding::Utf8Bom) {
        result.insert(result.begin(), {0xEF, 0xBB, 0xBF});
    }
    return result;
}

bool Document::changedOnDisk() const {
    if (path.empty()) {
        return false;
    }
    try {
        return readBytes(path) != originalBytes;
    } catch (...) {
        return true;
    }
}

void Document::save(const std::filesystem::path &target, const std::wstring &updatedText,
                    bool overwriteExternalChange) {
    auto absolute = std::filesystem::absolute(target);
    if (!overwriteExternalChange && !path.empty() && _wcsicmp(absolute.c_str(), path.c_str()) == 0 &&
        changedOnDisk()) {
        throw std::runtime_error("This file changed outside OpenNotepad. Reopen it or save a separate copy.");
    }
    auto normalized = normalizeNewlines(updatedText);
    auto bytes = encode(normalized);
    if (bytes.size() > maxFileBytes) {
        throw std::runtime_error(
            "The encoded document exceeds the 64 MB file limit. Save a smaller document.");
    }
    // Unchanged mixed-ending documents must round-trip without normalization.
    if (normalized == text && mixedEndings) {
        auto previous = decode(originalBytes, true);
        if (previous.encoding == encoding && previous.lineEnding == lineEnding) {
            bytes = originalBytes;
        }
    }
    const bool nextMixedEndings = decode(bytes, true).mixedEndings;
    std::filesystem::path temporary;
    bool created = false;
    for (unsigned int attempt = 0; attempt < 64; ++attempt) {
        temporary = absolute;
        temporary +=
            L".onp-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(attempt) + L".tmp";
        File file(CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL,
                              nullptr));
        if (file.get() == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_FILE_EXISTS) {
                continue;
            }
            throw std::runtime_error("The file could not be saved here. Try Save As in a writable folder.");
        }
        DWORD written = 0;
        if ((!bytes.empty() &&
             (!WriteFile(file.get(), bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) ||
              written != bytes.size())) ||
            !FlushFileBuffers(file.get())) {
            const auto name = temporary;
            // The handle must close before Windows can remove the incomplete file.
            file.close();
            DeleteFileW(name.c_str());
            throw std::runtime_error("The save did not finish. The original document was left untouched.");
        }
        created = true;
        break;
    }
    if (!created) {
        throw std::runtime_error("A temporary save file could not be created. Try saving in another folder.");
    }
    if (!overwriteExternalChange && !path.empty() && _wcsicmp(absolute.c_str(), path.c_str()) == 0 &&
        changedOnDisk()) {
        DeleteFileW(temporary.c_str());
        throw std::runtime_error("The file changed during saving. The original was not overwritten.");
    }
    const bool exists = GetFileAttributesW(absolute.c_str()) != INVALID_FILE_ATTRIBUTES;
    const BOOL replaced =
        exists ? ReplaceFileW(absolute.c_str(), temporary.c_str(), nullptr, 0, nullptr, nullptr)
               : MoveFileExW(temporary.c_str(), absolute.c_str(), MOVEFILE_WRITE_THROUGH);
    if (!replaced) {
        DeleteFileW(temporary.c_str());
        throw std::runtime_error("The file could not be replaced. Check permissions or use Save As.");
    }
    path = std::move(absolute);
    text = std::move(normalized);
    originalBytes = std::move(bytes);
    mixedEndings = nextMixedEndings;
}

const wchar_t *encodingName(Encoding encoding) {
    switch (encoding) {
    case Encoding::Utf8:
        return L"UTF-8";
    case Encoding::Utf8Bom:
        return L"UTF-8 BOM";
    case Encoding::Utf16LE:
        return L"UTF-16 LE";
    case Encoding::Utf16BE:
        return L"UTF-16 BE";
    case Encoding::Windows1252:
        return L"Windows-1252";
    }
    return L"UTF-8";
}

const wchar_t *lineEndingName(LineEnding ending) {
    switch (ending) {
    case LineEnding::CrLf:
        return L"CRLF";
    case LineEnding::Lf:
        return L"LF";
    case LineEnding::Cr:
        return L"CR";
    }
    return L"CRLF";
}

} // namespace onp
