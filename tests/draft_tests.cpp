#include "draft.h"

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
    std::filesystem::path folder = std::filesystem::temp_directory_path() /
                                   (L"OpenNotepad-drafts-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                    std::to_wstring(GetTickCount64()));
    Sandbox() {
        std::filesystem::create_directory(folder);
    }
    ~Sandbox() {
        std::error_code error;
        std::filesystem::remove_all(folder, error);
    }
};

std::vector<unsigned char> read(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void write(const std::filesystem::path &path, const std::vector<unsigned char> &bytes) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!file)
        throw std::runtime_error("Could not write draft fixture.");
}

void roundTrips(const std::filesystem::path &root) {
    using namespace onp;
    for (const auto encoding :
         {Encoding::Utf8, Encoding::Utf8Bom, Encoding::Utf16LE, Encoding::Utf16BE, Encoding::Windows1252}) {
        for (const auto ending : {LineEnding::CrLf, LineEnding::Lf, LineEnding::Cr}) {
            const auto folder = root / (std::to_wstring(static_cast<int>(encoding)) + L"-" +
                                        std::to_wstring(static_cast<int>(ending)));
            std::filesystem::create_directory(folder);
            Document original;
            original.encoding = encoding;
            original.lineEnding = ending;
            original.save(folder / L"notes café.txt", L"Original café\nSecond line\n");
            const auto live = original.text + L"Recovered 漢字 😀\n";
            std::filesystem::path saved;
            {
                DraftStore store(folder / L"drafts");
                store.save(original, live, true);
                saved = store.path();
                check(std::filesystem::exists(saved), "A draft was not created.");
                check(Document::open(original.path, true).originalBytes == original.originalBytes,
                      "Draft storage modified the original file.");
                rejects([&] { store.recover(); }, "Recovering must not abandon a currently owned draft.");
            }
            DraftStore recovered(folder / L"drafts");
            const auto draft = recovered.recover();
            check(draft.has_value(), "Named draft did not recover.");
            check(draft->text == live, "Recovery returned the baseline instead of edited text.");
            check(draft->document.path == original.path, "An unchanged original lost its path.");
            check(draft->document.originalBytes == original.originalBytes, "Recovery lost original bytes.");
            check(draft->document.text == original.text, "Recovery lost the text baseline.");
            check(draft->document.encoding == encoding && draft->document.lineEnding == ending,
                  "Recovery lost encoding or line endings.");
            check(draft->formatDirty, "Recovery lost pending format changes.");
            recovered.clear();
            check(!std::filesystem::exists(saved), "Explicitly discarded draft remained on disk.");
            check(std::filesystem::is_empty(folder / L"drafts"), "A recovery lock leaked after clearing.");
        }
    }
}

void independentNotes(const std::filesystem::path &root) {
    using namespace onp;
    const auto folder = root / L"independent";
    std::filesystem::path firstPath, secondPath;
    {
        DraftStore first(folder), second(folder), observer(folder);
        first.save(Document{}, L"First note 😀\r\n", false);
        second.save(Document{}, L"Second note 漢字", false);
        firstPath = first.path();
        secondPath = second.path();
        check(firstPath != secondPath, "Independent windows shared a draft file.");
        check(!observer.recover(), "A live window's draft was stolen.");
        first.save(Document{}, L"First note updated\n", false);
        check(first.path() == firstPath, "Updating a draft changed its identity.");
    }
    DraftStore first(folder), second(folder), third(folder);
    const auto a = first.recover();
    const auto b = second.recover();
    check(a && b && a->text != b->text, "Two separate notes were not recovered independently.");
    check(!third.recover(), "A claimed recovery file was recovered twice.");
    check(a->document.path.empty() && b->document.path.empty(), "Unnamed notes gained a file path.");
    first.clear();
    check(std::filesystem::exists(second.path()), "Clearing one note removed another note.");
    second.clear();
    check(std::filesystem::is_empty(folder), "Independent draft cleanup left files behind.");
}

void conflicts(const std::filesystem::path &root) {
    using namespace onp;
    const auto folder = root / L"conflicts";
    std::filesystem::create_directory(folder);
    Document document;
    document.save(folder / L"original.txt", L"Baseline");
    {
        DraftStore store(folder / L"drafts");
        store.save(document, L"Pending changes", false);
    }
    document.save(document.path, L"External changes");
    {
        DraftStore store(folder / L"drafts");
        const auto draft = store.recover();
        check(draft && draft->text == L"Pending changes", "Conflicted text was not recovered.");
        check(draft->document.path.empty(), "Recovery remained attached to an externally changed original.");
        check(Document::open(document.path).text == L"External changes", "Recovery overwrote external text.");
        store.clear();
    }
    {
        DraftStore store(folder / L"drafts");
        store.save(document, L"Changes before deletion", false);
    }
    std::filesystem::remove(document.path);
    DraftStore store(folder / L"drafts");
    const auto draft = store.recover();
    check(draft && draft->document.path.empty(), "A missing original was not detached safely.");
    check(draft->text == L"Changes before deletion", "A missing original lost its pending text.");
    store.clear();
}

void failures(const std::filesystem::path &root) {
    using namespace onp;
    const auto folder = root / L"failures";
    DraftStore store(folder);
    store.save(Document{}, L"Keep this note", false);
    const auto before = read(store.path());
    const HANDLE lock = CreateFileW(store.path().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    check(lock != INVALID_HANDLE_VALUE, "Could not lock draft fixture.");
    bool rejected = false;
    try {
        store.save(Document{}, L"Cannot replace locked file", false);
    } catch (const std::exception &) {
        rejected = true;
    }
    CloseHandle(lock);
    check(rejected, "A locked draft replacement should fail.");
    check(read(store.path()) == before, "A failed replacement destroyed the previous draft.");
    rejects([&] { store.save(Document{}, std::wstring(1, wchar_t{0xD800}), false); },
            "Incomplete Unicode must not replace a valid draft.");
    rejects([&] { store.save(Document{}, std::wstring(L"a\0b", 3), false); },
            "Embedded NUL must not truncate recovered text silently.");
    check(read(store.path()) == before, "Rejected Unicode changed a valid draft.");
    for (const auto &entry : std::filesystem::directory_iterator(folder))
        check(entry.path().extension() != L".tmp", "A failed draft write leaked a temporary file.");
    store.clear();

    const auto blocked = root / L"blocked";
    write(blocked, {'x'});
    DraftStore unavailable(blocked);
    rejects([&] { unavailable.save(Document{}, L"Not saved", false); },
            "An unavailable recovery directory should report failure.");
    check(read(blocked) == std::vector<unsigned char>{'x'}, "A failed save altered an unrelated file.");
}

void damagedFiles(const std::filesystem::path &root) {
    using namespace onp;
    const auto folder = root / L"damaged";
    std::filesystem::path path;
    {
        DraftStore store(folder);
        store.save(Document{}, L"Valid text 😀", false);
        path = store.path();
    }
    const auto valid = read(path);
    for (size_t length = 0; length < valid.size(); ++length) {
        const std::vector<unsigned char> truncated(valid.begin(),
                                                   valid.begin() + static_cast<ptrdiff_t>(length));
        write(path, truncated);
        DraftStore store(folder);
        rejects([&] { store.recover(); }, "A truncated recovery file was accepted.");
        check(read(path) == truncated, "A damaged recovery file was deleted or rewritten.");
    }
    for (size_t index = 0; index < valid.size(); ++index) {
        auto damaged = valid;
        damaged[index] ^= 0x40;
        write(path, damaged);
        DraftStore store(folder);
        rejects([&] { store.recover(); }, "Recovery failed to detect damaged content.");
        check(read(path) == damaged, "Damaged content was not preserved.");
    }
    write(path, valid);
    DraftStore store(folder);
    check(store.recover()->text == L"Valid text 😀", "A valid draft failed after corrupt-file checks.");
    store.clear();
}

} // namespace

int main() {
    try {
        Sandbox sandbox;
        roundTrips(sandbox.folder);
        independentNotes(sandbox.folder);
        conflicts(sandbox.folder);
        failures(sandbox.folder);
        damagedFiles(sandbox.folder);
        std::cout << checks << " recovery checks passed.\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "Recovery check " << checks << " failed: " << error.what() << '\n';
        return 1;
    }
}
