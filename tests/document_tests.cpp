#include "document.h"
#include "scroll.h"
#include "settings.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <thread>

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
    const auto preserved = protectedFile.originalBytes;
    rejects([&] { protectedFile.save(path, L"Unsupported \x1B control"); },
            "Unsupported controls must fail before replacing a file.");
    check(Document::open(path).originalBytes == preserved, "Rejected controls replaced the original file.");
    rejects([&] { protectedFile.save(path, std::wstring(L"a\0b", 3)); },
            "Embedded NUL must not replace a readable document.");
    check(Document::open(path).originalBytes == preserved, "Rejected NUL changed the original file.");
    const auto rejectedPath = folder / L"rejected.txt";
    rejects([&] { Document{}.save(rejectedPath, L"Unsupported \x1B control"); },
            "Unsupported controls must not create an unreadable document.");
    check(!std::filesystem::exists(rejectedPath), "A rejected save created a new file.");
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
    check(settings.smoothScroll, "Smooth scrolling should be enabled by default.");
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

struct FontReference {
    const std::vector<std::wstring> &offered;
    size_t records = 0;
    size_t missing = 0;
    std::wstring extra;
};

int CALLBACK checkNativeFont(const LOGFONTW *font, const TEXTMETRICW *, DWORD, LPARAM data) {
    if (!font->lfFaceName[0] || font->lfFaceName[0] == L'@')
        return 1;
    auto &reference = *reinterpret_cast<FontReference *>(data);
    ++reference.records;
    if (std::none_of(reference.offered.begin(), reference.offered.end(),
                     [&](const auto &name) { return _wcsicmp(name.c_str(), font->lfFaceName) == 0; }))
        ++reference.missing;
    if (reference.extra.empty() && _wcsicmp(font->lfFaceName, L"Segoe UI") != 0 &&
        _wcsicmp(font->lfFaceName, L"Georgia") != 0 && _wcsicmp(font->lfFaceName, L"Cambria") != 0)
        reference.extra = font->lfFaceName;
    return 1;
}

void installedFonts(const std::filesystem::path &folder) {
    const auto fonts = onp::Settings::fontNames();
    check(!fonts.empty(), "The system font list is empty.");
    check(std::is_sorted(
              fonts.begin(), fonts.end(),
              [](const auto &left, const auto &right) { return _wcsicmp(left.c_str(), right.c_str()) < 0; }),
          "Installed font families are not alphabetized.");
    check(std::adjacent_find(fonts.begin(), fonts.end(),
                             [](const auto &left, const auto &right) {
                                 return _wcsicmp(left.c_str(), right.c_str()) == 0;
                             }) == fonts.end(),
          "Installed font families contain duplicate entries.");
    FontReference reference{fonts};
    LOGFONTW query{};
    query.lfCharSet = DEFAULT_CHARSET;
    const auto dc = GetDC(nullptr);
    check(dc != nullptr, "Could not enumerate the Windows font reference.");
    EnumFontFamiliesExW(dc, &query, checkNativeFont, reinterpret_cast<LPARAM>(&reference), 0);
    ReleaseDC(nullptr, dc);
    check(reference.records > 0 && reference.missing == 0,
          "The font picker omits a font family reported by Windows.");
    const auto data = folder / L"font-preferences";
    SetEnvironmentVariableW(L"OPENNOTEPAD_DATA_DIR", data.c_str());
    onp::Settings settings;
    settings.font = reference.extra.empty() ? fonts.front() : reference.extra;
    check(settings.save(), "An installed nonpreset font could not be saved.");
    check(onp::Settings::load().font == settings.font,
          "An installed font reverted to a preset after reopening.");
    settings.font = L"OpenNotepad Missing Font";
    check(settings.save(), "The unavailable-font fixture could not be saved.");
    check(onp::Settings::load().font == L"Segoe UI", "An unavailable font did not fall back safely.");
    SetEnvironmentVariableW(L"OPENNOTEPAD_DATA_DIR", nullptr);
    std::cout << fonts.size() << " installed font families verified against Windows.\n";
}

void preferences(const std::filesystem::path &folder) {
    const auto data = folder / L"preferences";
    SetEnvironmentVariableW(L"OPENNOTEPAD_DATA_DIR", data.c_str());
    onp::Settings settings;
    settings.remember(folder / L"notes café 漢字.txt", 42);
    check(settings.save(), "Preferences did not save.");
    auto loaded = onp::Settings::load();
    auto olderWindow = loaded;
    check(loaded.recent.size() == 1 && loaded.recent[0].path == settings.recent[0].path,
          "Unicode history did not round-trip.");
    check(loaded.recent[0].position == 42, "Reading position did not round-trip.");
    const auto file = data / L"settings.ini";
    const auto original = onp::Document::open(file).originalBytes;
    const HANDLE lock = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    check(lock != INVALID_HANDLE_VALUE, "Could not lock preferences fixture.");
    settings.fontSize = 24;
    settings.autoSave = false;
    settings.smoothScroll = false;
    settings.defaultPromptShown = true;
    settings.recent.clear();
    const bool savedWhileLocked = settings.save();
    CloseHandle(lock);
    check(!savedWhileLocked, "A blocked preference replacement must report failure.");
    check(onp::Document::open(file).originalBytes == original,
          "A failed preference save partially changed existing settings.");
    loaded = onp::Settings::load();
    check(loaded.recent.size() == 1 && loaded.fontSize == 12, "A failed save lost preferences or history.");
    check(settings.save(), "Preferences did not save after the lock was released.");
    loaded = onp::Settings::load();
    check(loaded.recent.empty() && loaded.fontSize == 24 && !loaded.autoSave && !loaded.smoothScroll &&
              loaded.defaultPromptShown,
          "The complete preference transaction did not become visible.");
    olderWindow.fontSize = 18;
    check(olderWindow.save(), "An older window could not save its preferences.");
    check(onp::Settings::load().defaultPromptShown,
          "An older window reset the persisted first-launch default-app decision.");
    check(onp::Settings::load().fontSize == 18,
          "Preserving the first-launch decision prevented other preference updates.");
    check(!onp::Settings::load().smoothScroll,
          "An older window overwrote another window's smooth-scrolling preference.");
    std::atomic<int> failures{0};
    std::vector<std::thread> writers;
    for (int index = 0; index < 4; ++index) {
        writers.emplace_back([&, index] {
            auto snapshot = olderWindow;
            snapshot.fontSize = 10 + index;
            for (int pass = 0; pass < 8; ++pass)
                if (!snapshot.save())
                    ++failures;
        });
    }
    for (auto &writer : writers)
        writer.join();
    check(failures == 0, "Concurrent preference writers failed to serialize.");
    loaded = onp::Settings::load();
    check(loaded.defaultPromptShown, "Concurrent stale windows reset the first-launch decision.");
    check(loaded.fontSize >= 10 && loaded.fontSize <= 13,
          "Concurrent preference writes did not leave a complete settings snapshot.");
    for (const auto &entry : std::filesystem::directory_iterator(data))
        check(entry.path().extension() != L".tmp", "A preference save leaked a temporary file.");
    SetEnvironmentVariableW(L"OPENNOTEPAD_DATA_DIR", nullptr);
}

void multiWindowPreferences(const std::filesystem::path &folder) {
    const auto data = folder / L"multi-window-preferences";
    SetEnvironmentVariableW(L"OPENNOTEPAD_DATA_DIR", data.c_str());
    onp::Settings initial;
    initial.remember(folder / L"old.txt", 10);
    check(initial.save(), "Multi-window preferences fixture could not be saved.");
    auto first = onp::Settings::load();
    auto second = onp::Settings::load();
    first.fontSize = 24;
    first.autoSave = false;
    check(first.save(), "The first window's preference changes failed.");
    second.lineHeight = 180;
    check(second.save(), "The second window's preference changes failed.");
    auto latest = onp::Settings::load();
    check(latest.fontSize == 24 && !latest.autoSave && latest.lineHeight == 180,
          "An old window overwrote unrelated preferences from another window.");
    check(second.fontSize == 24 && !second.autoSave,
          "A successful save did not refresh the window's preference baseline.");
    first.fontSize = 30;
    second.fontSize = 32;
    check(first.save() && second.save(), "Conflicting preference updates failed.");
    check(onp::Settings::load().fontSize == 32,
          "An explicit newer update did not win a same-preference conflict.");
    first.clearHistory();
    check(first.save(), "Clearing recent history failed.");
    second.remember(folder / L"old.txt", 99);
    check(second.save(), "An older window could not save after another window cleared history.");
    check(onp::Settings::load().recent.empty() && second.recent.empty(),
          "A stale close-time reading position restored explicitly cleared history.");
    second.remember(folder / L"new.txt", 20);
    check(second.save(), "New history could not be saved after refreshing a cleared history.");
    latest = onp::Settings::load();
    check(latest.recent.size() == 1 && latest.positionFor(folder / L"new.txt") == 20,
          "A history clear prevented later intentional history updates.");

    first = onp::Settings::load();
    second = onp::Settings::load();
    first.remember(folder / L"first.txt", 30);
    second.remember(folder / L"second.txt", 40);
    check(first.save() && second.save(), "Independent recent-file updates failed.");
    latest = onp::Settings::load();
    check(latest.recent.size() == 3 && latest.positionFor(folder / L"first.txt") == 30 &&
              latest.positionFor(folder / L"second.txt") == 40,
          "One window lost another window's independent recent-file update.");

    first = onp::Settings::load();
    second = onp::Settings::load();
    first.clearHistory();
    check(first.save(), "The first history clear failed.");
    second.clearHistory();
    second.remember(folder / L"after-clear.txt", 50);
    check(second.save(), "An explicit clear followed by opening a file failed.");
    latest = onp::Settings::load();
    check(latest.recent.size() == 1 && latest.positionFor(folder / L"after-clear.txt") == 50,
          "Clearing history removed a file intentionally remembered afterward.");

    first = onp::Settings::load();
    first.clearHistory();
    const auto file = data / L"settings.ini";
    const HANDLE lock = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    check(lock != INVALID_HANDLE_VALUE, "Could not lock the multi-window settings fixture.");
    const bool saved = first.save();
    CloseHandle(lock);
    check(!saved, "A blocked history clear incorrectly reported success.");
    check(onp::Settings::load().recent.size() == 1, "A failed history clear changed existing history.");
    check(first.save() && onp::Settings::load().recent.empty(),
          "A failed history clear was not retained for retry.");

    first = onp::Settings::load();
    second = onp::Settings::load();
    second.remember(folder / L"stale.txt", 60);
    first.clearHistory();
    check(first.save() && second.save(), "Clearing an already-empty history failed.");
    check(onp::Settings::load().recent.empty(),
          "Clearing an empty history did not invalidate another window's stale history.");

    first = onp::Settings::load();
    second = onp::Settings::load();
    for (int i = 0; i < 8; ++i)
        first.remember(folder / (L"first-" + std::to_wstring(i) + L".txt"), i);
    for (int i = 0; i < 8; ++i)
        second.remember(folder / (L"second-" + std::to_wstring(i) + L".txt"), i);
    check(first.save() && second.save(), "Merging full recent-file lists failed.");
    latest = onp::Settings::load();
    check(latest.recent.size() == 8 && latest.recent.front().path == folder / L"second-7.txt",
          "Merged recent-file lists exceeded their limit or lost their most recent file.");
    SetEnvironmentVariableW(L"OPENNOTEPAD_DATA_DIR", nullptr);
}

void scrollAnimation() {
    onp::ScrollAnimation animation;
    check(!animation.active() && animation.finished(0), "An idle scroll animation is not finished.");
    animation.start({7, 0}, {7, 120}, 1000);
    check(animation.active(), "A nonzero scroll did not start its animation.");
    check(animation.position(999).y == 0 && animation.position(1000).y == 0,
          "A new animation jumped before its starting time.");
    check(animation.position(1060).y == 105, "Scroll easing is not the intended short cubic ease-out.");
    LONG previous = 0;
    for (ULONGLONG time = 1000; time <= 1120; time += 10) {
        const auto point = animation.position(time);
        check(point.x == 7 && point.y >= previous && point.y <= 120,
              "A downward scroll changed its horizontal position, reversed, or overshot.");
        previous = point.y;
    }
    check(animation.finished(1120) && animation.position(1200).y == 120,
          "A completed animation did not settle exactly at the native destination.");
    animation.start({7, 120}, {7, 0}, 2000);
    previous = 120;
    for (ULONGLONG time = 2000; time <= 2120; time += 10) {
        const auto point = animation.position(time);
        check(point.x == 7 && point.y <= previous && point.y >= 0,
              "An upward scroll reversed or overshot its destination.");
        previous = point.y;
    }
    animation.start({0, 0}, {0, 120}, 3000);
    const auto midway = animation.position(3060);
    animation.start(midway, {0, 240}, 3060);
    check(animation.position(3060).y == midway.y && animation.position(3180).y == 240,
          "Retargeting a scroll introduced a jump or lost the accumulated destination.");
    animation.stop();
    check(!animation.active() && animation.finished(3060), "Stopping a scroll left an active animation.");
    animation.start({0, 10}, {0, 10}, 4000);
    check(!animation.active(), "A clamped or zero-distance scroll started an unnecessary animation.");
    const auto low = (std::numeric_limits<LONG>::min)();
    const auto high = (std::numeric_limits<LONG>::max)();
    animation.start({0, low}, {0, high}, 5000);
    check(animation.position(5000).y == low && animation.position(5120).y == high &&
              animation.position(5060).y > 0,
          "Large virtual scroll coordinates overflowed during interpolation.");
}

void associationRecommendations() {
    const auto associations = onp::Settings::fileAssociations();
    check(associations.size() == 14, "The default-file guide lost a supported file type.");
    size_t recommended = 0, optional = 0, tables = 0;
    bool anyDefault = false;
    std::vector<std::wstring> seen;
    for (const auto &association : associations) {
        const std::wstring extension = association.extension;
        check(!extension.empty() && extension.front() == L'.' && extension.find(L':') == std::wstring::npos,
              "The default-file guide includes a link protocol or invalid extension.");
        check(std::find(seen.begin(), seen.end(), extension) == seen.end(),
              "The default-file guide includes a duplicate extension.");
        seen.push_back(extension);
        check(association.description[0] && !association.currentApp.empty(),
              "An association is missing its description or current default status.");
        anyDefault = anyDefault || association.isDefault;
        if (association.advice == onp::AssociationAdvice::Recommended) {
            ++recommended;
            check(extension == L".txt" || extension == L".text" || extension == L".log" ||
                      extension == L".md" || extension == L".markdown",
                  "A nonrecommended format was promoted to an everyday text default.");
        } else if (association.advice == onp::AssociationAdvice::Spreadsheet) {
            ++tables;
            check(extension == L".csv" || extension == L".tsv",
                  "The spreadsheet recommendation includes a nontabular format.");
        } else {
            ++optional;
        }
    }
    check(recommended == 5 && optional == 7 && tables == 2,
          "Recommended, optional, and spreadsheet formats were classified incorrectly.");
    check(onp::Settings::hasDefaultAssociation() == anyDefault,
          "First-launch default detection disagrees with the default-file guide.");
}

void concurrentReaders(const std::filesystem::path &folder) {
    const auto path = folder / L"concurrent.txt";
    onp::Document document;
    document.save(path, L"Snapshot");
    std::atomic<bool> running{true};
    std::atomic<int> reads{0};
    std::atomic<int> invalid{0};
    std::thread reader([&] {
        while (running) {
            try {
                const auto snapshot = onp::Document::open(path);
                if (snapshot.text.find(L"Snapshot") != 0)
                    ++invalid;
                ++reads;
            } catch (const std::exception &) {
            }
        }
    });
    Sleep(10);
    int failures = 0;
    for (int i = 0; i < 100; ++i) {
        try {
            document.save(path, L"Snapshot " + std::to_wstring(i));
        } catch (const std::exception &) {
            ++failures;
        }
    }
    running = false;
    reader.join();
    check(reads > 0, "Concurrent reader did not exercise the file.");
    check(failures == 0, "A document reader blocked atomic saving.");
    check(invalid == 0, "A concurrent reader observed a partial file.");
    check(onp::Document::open(path).text == L"Snapshot 99", "Concurrent saving lost the final text.");
}

} // namespace

int main() {
    try {
        Sandbox sandbox;
        encodings();
        files(sandbox.path);
        history();
        installedFonts(sandbox.path);
        preferences(sandbox.path);
        multiWindowPreferences(sandbox.path);
        associationRecommendations();
        scrollAnimation();
        concurrentReaders(sandbox.path);
        std::cout << checks << " checks passed.\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Failed after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
}
