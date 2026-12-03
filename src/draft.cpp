#include "draft.h"
#include "settings.h"

#include <objbase.h>

#include <algorithm>
#include <fstream>
#include <utility>

namespace onp {
namespace {

constexpr size_t maxDraftBytes = maxFileBytes * 3 + 65572;

uint32_t checksum(const std::vector<unsigned char> &bytes, size_t length) {
    uint32_t value = 2166136261u;
    for (size_t i = 0; i < length; ++i)
        value = (value ^ bytes[i]) * 16777619u;
    return value;
}

std::wstring uniqueName() {
    GUID id{};
    wchar_t name[40]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, name, 40))
        throw std::runtime_error("A recovery file could not be created.");
    return name;
}

bool validText(const std::wstring &text) {
    for (size_t i = 0; i < text.size(); ++i) {
        const auto ch = text[i];
        if (ch == 0)
            return false;
        if (ch >= 0xD800 && ch <= 0xDBFF) {
            if (++i == text.size() || text[i] < 0xDC00 || text[i] > 0xDFFF)
                return false;
        } else if (ch >= 0xDC00 && ch <= 0xDFFF) {
            return false;
        }
    }
    return true;
}

void append32(std::vector<unsigned char> &bytes, uint32_t value) {
    for (int i = 0; i < 4; ++i)
        bytes.push_back(static_cast<unsigned char>(value >> (i * 8)));
}

void appendText(std::vector<unsigned char> &bytes, const std::wstring &text) {
    append32(bytes, static_cast<uint32_t>(text.size()));
    for (const auto ch : text) {
        bytes.push_back(static_cast<unsigned char>(ch & 0xFF));
        bytes.push_back(static_cast<unsigned char>(ch >> 8));
    }
}

struct Reader {
    const std::vector<unsigned char> &bytes;
    size_t position = 8;

    uint32_t next32() {
        if (bytes.size() - position < 4)
            throw std::runtime_error("Incomplete recovery file.");
        uint32_t result = 0;
        for (int i = 0; i < 4; ++i)
            result |= static_cast<uint32_t>(bytes[position++]) << (i * 8);
        return result;
    }

    std::wstring nextText(size_t limit) {
        const auto length = next32();
        if (length > limit || length > (bytes.size() - position) / 2)
            throw std::runtime_error("Invalid recovery text.");
        std::wstring text;
        text.reserve(length);
        for (uint32_t i = 0; i < length; ++i) {
            text.push_back(static_cast<wchar_t>(bytes[position] | (bytes[position + 1] << 8)));
            position += 2;
        }
        if (!validText(text))
            throw std::runtime_error("Invalid Unicode in recovery file.");
        return text;
    }
};

Draft readDraft(const std::filesystem::path &path) {
    const auto size = std::filesystem::file_size(path);
    if (size < 28 || size > maxDraftBytes)
        throw std::runtime_error("Invalid recovery file size.");
    std::ifstream file(path, std::ios::binary);
    std::vector<unsigned char> bytes(static_cast<size_t>(size));
    if (!file.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("The recovery file could not be read.");
    const std::string magic(bytes.begin(), bytes.begin() + 8);
    if (magic != "ONPD0001" && magic != "ONPD0002" && magic != "ONPD0003")
        throw std::runtime_error("Unknown recovery format.");
    if (magic == "ONPD0003") {
        Reader footer{bytes, bytes.size() - 4};
        if (footer.next32() != checksum(bytes, bytes.size() - 4))
            throw std::runtime_error("The recovery file is damaged.");
        bytes.resize(bytes.size() - 4);
    }
    Reader reader{bytes};
    const auto encoding = reader.next32();
    const auto ending = reader.next32();
    const auto flags = reader.next32();
    if (encoding > static_cast<uint32_t>(Encoding::Windows1252) ||
        ending > static_cast<uint32_t>(LineEnding::Cr) || flags > 1)
        throw std::runtime_error("Invalid recovery metadata.");
    Draft draft;
    draft.formatDirty = flags != 0;
    draft.text = reader.nextText(maxFileBytes);
    const auto originalPath = reader.nextText(32768);
    const size_t originalSize = magic != "ONPD0001" ? reader.next32() : bytes.size() - reader.position;
    if (originalSize > maxFileBytes || originalSize != bytes.size() - reader.position)
        throw std::runtime_error("Invalid recovery baseline.");
    const std::vector<unsigned char> original(bytes.begin() + static_cast<ptrdiff_t>(reader.position),
                                              bytes.end());
    draft.document = Document::decode(original, true);
    draft.document.encoding = static_cast<Encoding>(encoding);
    draft.document.lineEnding = static_cast<LineEnding>(ending);
    if (!originalPath.empty()) {
        try {
            if (Document::open(originalPath, true).originalBytes == original)
                draft.document.path = originalPath;
        } catch (const std::exception &) {
            // A missing or changed original must never be overwritten during recovery.
        }
    }
    return draft;
}

void writeAtomically(const std::filesystem::path &path, const std::vector<unsigned char> &bytes) {
    auto temporary = path;
    temporary += uniqueName() + L".tmp";
    const HANDLE file =
        CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        throw std::runtime_error("The recovery file could not be created.");
    DWORD written = 0;
    const bool complete =
        WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
        written == bytes.size() && FlushFileBuffers(file);
    CloseHandle(file);
    if (!complete) {
        DeleteFileW(temporary.c_str());
        throw std::runtime_error("The recovery file could not be written completely.");
    }
    const bool exists = GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
    const BOOL replaced = exists ? ReplaceFileW(path.c_str(), temporary.c_str(), nullptr, 0, nullptr, nullptr)
                                 : MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH);
    if (!replaced) {
        DeleteFileW(temporary.c_str());
        throw std::runtime_error("The recovery file could not be saved.");
    }
}

} // namespace

DraftStore::DraftStore() : DraftStore(Settings::dataDirectory() / L"drafts") {}
DraftStore::DraftStore(std::filesystem::path folder) : folder_(std::move(folder)) {}
DraftStore::~DraftStore() {
    release();
}

void DraftStore::release() {
    if (lock_ != INVALID_HANDLE_VALUE)
        CloseHandle(lock_);
    lock_ = INVALID_HANDLE_VALUE;
    path_.clear();
}

void DraftStore::swap(DraftStore &other) noexcept {
    folder_.swap(other.folder_);
    path_.swap(other.path_);
    std::swap(lock_, other.lock_);
}

bool DraftStore::claim(const std::filesystem::path &path) {
    auto lockPath = path;
    lockPath += L".lock";
    const HANDLE lock = CreateFileW(lockPath.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                                    FILE_ATTRIBUTE_HIDDEN | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (lock == INVALID_HANDLE_VALUE)
        return false;
    release();
    lock_ = lock;
    path_ = path;
    return true;
}

std::optional<Draft> DraftStore::recover() {
    if (!path_.empty())
        throw std::runtime_error("Finish the current note before recovering another draft.");
    std::error_code error;
    if (!std::filesystem::exists(folder_, error))
        return std::nullopt;
    std::vector<std::filesystem::directory_entry> files;
    for (const auto &entry : std::filesystem::directory_iterator(folder_)) {
        if (entry.is_regular_file() && entry.path().extension() == L".onp")
            files.push_back(entry);
    }
    std::sort(files.begin(), files.end(),
              [](const auto &a, const auto &b) { return a.last_write_time() > b.last_write_time(); });
    bool unreadable = false;
    for (const auto &file : files) {
        if (!claim(file.path()))
            continue;
        try {
            return readDraft(file.path());
        } catch (const std::exception &) {
            release();
            unreadable = true;
        }
    }
    if (unreadable)
        throw std::runtime_error("A saved draft could not be read. It was kept in the recovery folder.");
    return std::nullopt;
}

void DraftStore::save(const Document &document, const std::wstring &text, bool formatDirty) {
    if (text.size() > maxFileBytes || document.path.wstring().size() > 32768 ||
        document.originalBytes.size() > maxFileBytes || !validText(text) ||
        !validText(document.path.wstring()))
        throw std::runtime_error("This note cannot be stored as a recovery draft.");
    std::filesystem::create_directories(folder_);
    if (path_.empty() && !claim(folder_ / (L"draft-" + uniqueName() + L".onp")))
        throw std::runtime_error("The recovery file could not be locked.");
    std::vector<unsigned char> bytes{'O', 'N', 'P', 'D', '0', '0', '0', '3'};
    append32(bytes, static_cast<uint32_t>(document.encoding));
    append32(bytes, static_cast<uint32_t>(document.lineEnding));
    append32(bytes, formatDirty ? 1 : 0);
    appendText(bytes, normalizeNewlines(text));
    appendText(bytes, document.path.wstring());
    append32(bytes, static_cast<uint32_t>(document.originalBytes.size()));
    bytes.insert(bytes.end(), document.originalBytes.begin(), document.originalBytes.end());
    append32(bytes, checksum(bytes, bytes.size()));
    writeAtomically(path_, bytes);
}

void DraftStore::clear() {
    if (!path_.empty())
        std::filesystem::remove(path_);
    release();
}

} // namespace onp
