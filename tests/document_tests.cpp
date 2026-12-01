#include "document.h"
#include "settings.h"

#include <windows.h>

#include <fstream>
#include <functional>
#include <iostream>

namespace {

int checks = 0;

void check(bool condition, const char *message) {
    ++checks;
    if (!condition)
        throw std::runtime_error(message);
}

void rejects(const std::function<void()> &action, const char *message) {
    bool rejected = false;
    try {
        action();
    } catch (const std::exception &) {
        rejected = true;
    }
    check(rejected, message);
}

struct Sandbox {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
                                 (L"OpenNotepad-tests-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                  std::to_wstring(GetTickCount64()));
    Sandbox() {
        if (!std::filesystem::create_directory(path))
            throw std::runtime_error("Could not create test folder.");
    }
    ~Sandbox() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

void write(const std::filesystem::path &path, const std::vector<unsigned char> &bytes) {
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!file)
        throw std::runtime_error("Could not write test file.");
}

void encodings() {
    using namespace onp;
    for (const auto encoding :
         {Encoding::Utf8, Encoding::Utf8Bom, Encoding::Utf16LE, Encoding::Utf16BE, Encoding::Windows1252}) {
        for (const auto ending : {LineEnding::CrLf, LineEnding::Lf, LineEnding::Cr}) {
            Document original;
            original.encoding = encoding;
            original.lineEnding = ending;
            const std::wstring text =
                encoding == Encoding::Windows1252 ? L"Café €\nNotes\n" : L"Café € 漢字 😀\nNotes\n";
            const auto bytes = original.encode(text);
            const auto loaded = Document::decode(bytes, true);
            check(loaded.text == text, "Text changed during encoding round trip.");
            check(loaded.encoding == encoding, "Encoding was not retained.");
            check(loaded.lineEnding == ending, "Line endings were not retained.");
            check(loaded.encode(loaded.text) == bytes, "Byte round trip failed.");
        }
    }
    check(Document::decode({}).text.empty(), "Empty file should open.");
    check(Document::decode({0xEF, 0xBB, 0xBF}).encoding == Encoding::Utf8Bom, "Empty BOM file failed.");
    check(Document::decode({0xFF, 0xFE}).text.empty(), "Empty UTF-16 file failed.");
    check(normalizeNewlines(L"a\r\nb\rc\n") == L"a\nb\nc\n", "Newline normalization failed.");
    check(windowsNewlines(L"a\nb\r\nc\r") == L"a\r\nb\r\nc\r\n", "Windows newlines failed.");
    check(Document::decode({'a', '\r', '\n', 'b', '\n'}).mixedEndings, "Mixed endings not detected.");
    rejects([] { Document::decode({0xFF, 0xFE, 0x61}); }, "Odd UTF-16 should fail.");
    rejects([] { Document::decode({0xFF, 0xFE, 0x00, 0xD8}); }, "Unpaired UTF-16 should fail.");
    rejects([] { Document::decode({0x00, 0x00, 0xFE, 0xFF}); }, "UTF-32 should fail.");
    rejects([] { Document::decode({0xC3, 0x28}); }, "Invalid UTF-8 should ask for encoding.");
    rejects([] { Document::decode({0xEF, 0xBB, 0xBF, 0xC3, 0x28}, true); },
            "Invalid UTF-8 BOM must not fall back.");
    rejects([] { Document::decode({'a', 0, 'b'}); }, "Binary content should fail.");
    rejects([] { Document::decode({0x1B, '[', '3', '1', 'm'}); }, "Control sequences should fail safely.");
    Document legacy;
    legacy.encoding = Encoding::Windows1252;
    rejects([&] { legacy.encode(L"漢字"); }, "Legacy encoding must not replace unsupported characters.");
    rejects([&] { legacy.encode(std::wstring(1, static_cast<wchar_t>(0xD800))); },
            "Invalid text should fail.");
    const std::wstring longLine(1024 * 1024, L'x');
    check(Document::decode(Document{}.encode(longLine)).text == longLine, "One-megabyte line failed.");
}

void files(const std::filesystem::path &folder) {
    using namespace onp;
    const auto path = folder / L"notes café 漢字.txt";
    Document created;
    created.save(path, L"First line\nSecond line");
    check(std::filesystem::exists(path), "Save did not create a file.");
    check(!created.changedOnDisk(), "Saved file should match disk.");
    auto loaded = Document::open(path);
    check(loaded.text == L"First line\nSecond line", "Saved text did not reopen.");
    loaded.save(path, L"Changed\n");
    check(Document::open(path).text == L"Changed\n", "Replace did not save text.");
    const auto copy = folder / L"copy.md";
    loaded.save(copy, loaded.text);
    check(Document::open(copy).text == L"Changed\n", "Save As failed.");

    auto conflict = Document::open(path);
    write(path, {'O', 't', 'h', 'e', 'r'});
    check(conflict.changedOnDisk(), "External change was not detected.");
    rejects([&] { conflict.save(path, L"Overwrite"); }, "External changes must not be overwritten silently.");
    check(Document::open(path).text == L"Other", "Conflict handling damaged file.");
    conflict.save(path, L"Explicit overwrite", true);
    check(Document::open(path).text == L"Explicit overwrite", "Explicit overwrite failed.");

    auto mixed = Document::decode({'a', '\r', '\n', 'b', '\n', 'c', '\r'});
    const auto mixedPath = folder / L"mixed.txt";
    const auto mixedBytes = mixed.originalBytes;
    mixed.save(mixedPath, mixed.text);
    check(Document::open(mixedPath).originalBytes == mixedBytes, "Unchanged mixed endings were rewritten.");
    mixed.save(mixedPath, mixed.text + L"d\n");
    check(!Document::open(mixedPath).mixedEndings, "Edited mixed endings should normalize explicitly.");

    auto protectedFile = Document::open(path);
    SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_READONLY);
    rejects([&] { protectedFile.save(path, L"Should fail"); }, "Read-only save should fail.");
    SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
    check(Document::open(path).text == L"Explicit overwrite", "Failed save damaged original.");
    rejects([&] { loaded.save(folder / L"missing" / L"file.txt", L"No"); },
            "Missing folder save should fail.");
    rejects([&] { Document::open(folder / L"missing.txt"); }, "Missing file should fail.");

    std::filesystem::remove(path);
    check(protectedFile.changedOnDisk(), "Deleted file should be an external change.");
    for (const auto &item : std::filesystem::directory_iterator(folder)) {
        check(item.path().extension() != L".tmp", "Temporary file leaked after save failure.");
    }
}

void history() {
    onp::Settings settings;
    check(settings.fontSize == 12, "Default text size should stay compact.");
    check(settings.lineHeight == 120, "Default line spacing should stay compact.");
    for (int i = 0; i < 12; ++i) {
        settings.remember(L"C:\\sample\\" + std::to_wstring(i) + L".txt", i * 10);
    }
    check(settings.recent.size() == 8, "History must stay bounded.");
    settings.remember(L"C:\\sample\\11.txt", 123);
    check(settings.recent.size() == 8, "History should not duplicate files.");
    check(settings.positionFor(L"c:\\SAMPLE\\11.txt") == 123, "History should ignore path case.");
    check(settings.positionFor(L"C:\\absent.txt") == 0, "Unknown file should start at beginning.");
    settings.remember({}, 0);
    check(settings.recent.size() == 8, "Untitled documents should not enter history.");
}

} // namespace

int main() {
    try {
        Sandbox sandbox;
        encodings();
        files(sandbox.path);
        history();
        std::cout << checks << " checks passed.\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Failed after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
}
