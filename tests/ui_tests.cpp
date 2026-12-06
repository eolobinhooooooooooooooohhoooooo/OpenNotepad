#include "commands.h"
#include "document.h"
#include "draft.h"
#include "resource.h"
#include "settings.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <richedit.h>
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

struct TestProcess {
    PROCESS_INFORMATION process{};
    std::filesystem::path folder = std::filesystem::temp_directory_path() /
                                   (L"OpenNotepad-ui-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                    std::to_wstring(GetTickCount64()));
    std::filesystem::path data = folder / L"data";
    TestProcess() {
        if (!std::filesystem::create_directory(folder))
            throw std::runtime_error("Could not create UI test folder.");
        std::filesystem::create_directory(data);
        SetEnvironmentVariableW(L"OPENNOTEPAD_DATA_DIR", data.c_str());
    }
    void crash() {
        if (process.hProcess) {
            TerminateProcess(process.hProcess, 0);
            WaitForSingleObject(process.hProcess, 3000);
            CloseHandle(process.hProcess);
            CloseHandle(process.hThread);
            process = {};
        }
    }
    void start(const std::wstring &executable, const std::filesystem::path &file = {}, bool visible = false) {
        SetEnvironmentVariableW(L"OPENNOTEPAD_DATA_DIR", data.c_str());
        auto command = L"\"" + executable + L"\"";
        if (!file.empty())
            command += L" \"" + file.wstring() + L"\"";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESHOWWINDOW;
        startup.wShowWindow = visible ? SW_SHOWNORMAL : SW_HIDE;
        check(CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup,
                             &process) != FALSE,
              "Application did not start.");
        WaitForInputIdle(process.hProcess, 10000);
    }
    ~TestProcess() {
        crash();
        SetFileAttributesW((data / L"settings.ini").c_str(), FILE_ATTRIBUTE_NORMAL);
        std::error_code error;
        std::filesystem::remove_all(folder, error);
    }
};

struct WindowSearch {
    DWORD pid;
    HWND window = nullptr;
    const wchar_t *title = nullptr;
};

BOOL CALLBACK findWindow(HWND window, LPARAM data) {
    auto &search = *reinterpret_cast<WindowSearch *>(data);
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    wchar_t name[64]{};
    GetClassNameW(window, name, 64);
    wchar_t title[128]{};
    GetWindowTextW(window, title, 128);
    if (pid == search.pid && (search.title ? wcscmp(name, L"#32770") == 0 &&
                                                 wcscmp(title, search.title) == 0 && IsWindowVisible(window)
                                           : wcscmp(name, L"OpenNotepad.MainWindow") == 0)) {
        search.window = window;
        return FALSE;
    }
    return TRUE;
}

bool waitFor(const std::function<bool()> &condition, int timeout = 5000) {
    const auto end = GetTickCount64() + timeout;
    do {
        if (condition())
            return true;
        Sleep(50);
    } while (GetTickCount64() < end);
    return condition();
}

bool diskTextEquals(const std::filesystem::path &path, const std::wstring &expected) {
    try {
        return onp::Document::open(path).text == expected;
    } catch (const std::exception &) {
        return false;
    }
}

HWND dialogFor(DWORD pid, const wchar_t *title) {
    WindowSearch search{pid, nullptr, title};
    EnumWindows(findWindow, reinterpret_cast<LPARAM>(&search));
    return search.window;
}

HWND mainWindow(DWORD pid) {
    WindowSearch search{pid};
    waitFor([&] {
        EnumWindows(findWindow, reinterpret_cast<LPARAM>(&search));
        return search.window && GetDlgItem(search.window, 100);
    });
    check(search.window != nullptr, "Application window did not appear.");
    return search.window;
}

void discardNew(HWND window, DWORD pid) {
    PostMessageW(window, WM_COMMAND, onp::New, 0);
    HWND prompt = nullptr;
    check(waitFor([&] {
              prompt = dialogFor(pid, L"Unsaved changes");
              return prompt != nullptr;
          }),
          "Unsaved changes were not confirmed before replacing a note.");
    SendMessageW(prompt, WM_COMMAND, IDNO, 0);
    check(waitFor([&] { return SendMessageW(GetDlgItem(window, 100), WM_GETTEXTLENGTH, 0, 0) == 0; }),
          "Discard did not create an empty note.");
}

size_t draftCount(const std::filesystem::path &folder) {
    size_t count = 0;
    if (std::filesystem::exists(folder)) {
        for (const auto &entry : std::filesystem::directory_iterator(folder))
            if (entry.path().extension() == L".onp")
                ++count;
    }
    return count;
}

std::wstring text(HWND editor) {
    const auto length = SendMessageW(editor, WM_GETTEXTLENGTH, 0, 0);
    std::wstring value(static_cast<size_t>(length) + 1, L'\0');
    const auto copied =
        SendMessageW(editor, WM_GETTEXT, value.size(), reinterpret_cast<LPARAM>(value.data()));
    value.resize(static_cast<size_t>(copied));
    return onp::normalizeNewlines(value);
}

struct LockedFile {
    HANDLE handle;
    explicit LockedFile(const std::filesystem::path &path)
        : handle(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)) {
        check(handle != INVALID_HANDLE_VALUE, "Could not lock the failure-path fixture.");
    }
    ~LockedFile() {
        CloseHandle(handle);
    }
};

void acknowledge(DWORD pid, const wchar_t *title) {
    HWND prompt = nullptr;
    HWND button = nullptr;
    check(waitFor([&] {
              prompt = dialogFor(pid, title);
              button = GetDlgItem(prompt, IDOK);
              if (!button)
                  button = GetDlgItem(prompt, IDCANCEL);
              return prompt && button;
          }),
          "The expected failure-path message did not appear.");
    PostMessageW(button, BM_CLICK, 0, 0);
    check(waitFor([&] { return !IsWindow(prompt); }), "The failure-path message did not close.");
}

void checkMessageAppearance(HWND dialog);

void failurePaths(const std::wstring &executable) {
    TestProcess test;
    const auto path = test.folder / L"Failure paths.txt";
    onp::Document source;
    source.save(path, L"Original");
    test.start(executable, path);
    auto window = mainWindow(test.process.dwProcessId);
    auto editor = GetDlgItem(window, 100);
    check(waitFor([&] { return text(editor) == L"Original"; }), "Failure-path sample did not open.");
    source.save(path, L"External");
    SendMessageW(editor, EM_SETSEL, 0, -1);
    SendMessageW(editor, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"Pending draft"));
    const auto drafts = test.data / L"drafts";
    check(waitFor([&] { return draftCount(drafts) == 1; }), "The failure-path draft was not saved.");
    std::filesystem::path draft;
    for (const auto &entry : std::filesystem::directory_iterator(drafts))
        if (entry.path().extension() == L".onp")
            draft = entry.path();
    {
        LockedFile lock(draft);
        // Model a completed save whose subsequent draft cleanup failed: clean editor, retained draft.
        SendMessageW(editor, EM_SETMODIFY, FALSE, 0);
        PostMessageW(window, WM_COMMAND, onp::RecentFirst, 0);
        acknowledge(test.process.dwProcessId, L"OpenNotepad");
        check(text(editor) == L"External", "The document was not loaded before the cleanup failure.");
        check((GetWindowLongPtrW(editor, GWL_STYLE) & ES_READONLY) == 0,
              "A draft cleanup failure left a newly opened file outside editing mode.");
    }
    SendMessageW(editor, EM_SETSEL, 0, -1);
    SendMessageW(editor, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"After cleanup failure"));
    check(waitFor([&] { return diskTextEquals(path, L"After cleanup failure"); }),
          "A failed draft cleanup left loading active and permanently blocked autosave.");
    check(SendMessageW(editor, EM_GETMODIFY, 0, 0) == 0,
          "Autosave after a cleanup failure did not clear the modified flag.");
    SendMessageW(window, WM_CLOSE, 0, 0);
    check(WaitForSingleObject(test.process.hProcess, 5000) == WAIT_OBJECT_0,
          "The cleanup failure test window did not close.");
    test.crash();

    test.start(executable, path);
    window = mainWindow(test.process.dwProcessId);
    editor = GetDlgItem(window, 100);
    check(waitFor([&] { return text(editor) == L"After cleanup failure"; }),
          "The history failure-path sample did not reopen.");
    TestProcess second;
    second.data = test.data;
    second.start(executable, path);
    const auto secondWindow = mainWindow(second.process.dwProcessId);
    check(waitFor([&] { return text(GetDlgItem(secondWindow, 100)) == L"After cleanup failure"; }),
          "The older history window did not open.");
    PostMessageW(window, WM_COMMAND, onp::ClearHistory, 0);
    check(waitFor([&] { return text(GetDlgItem(window, onp::AutoSaveSetting)) == L"History cleared"; }),
          "Clearing history did not provide nonmodal feedback.");
    check(dialogFor(test.process.dwProcessId, L"OpenNotepad") == nullptr,
          "Clearing history opened an unnecessary confirmation.");
    check(onp::Settings::load().recent.empty(), "History was not cleared before the stale window closed.");
    SendMessageW(secondWindow, WM_CLOSE, 0, 0);
    check(WaitForSingleObject(second.process.hProcess, 5000) == WAIT_OBJECT_0,
          "The older history window did not close.");
    check(onp::Settings::load().recent.empty(), "Closing another window restored cleared history.");
    SendMessageW(window, WM_CLOSE, 0, 0);
    check(WaitForSingleObject(test.process.hProcess, 5000) == WAIT_OBJECT_0,
          "The history-clearing window did not close.");
}

void cancellationPaths(const std::wstring &executable) {
    TestProcess test;
    test.start(executable);
    auto window = mainWindow(test.process.dwProcessId);
    auto editor = GetDlgItem(window, 100);
    const std::wstring pending = L"Keep this note after cancellation";
    SendMessageW(editor, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(pending.c_str()));
    const auto drafts = test.data / L"drafts";
    check(waitFor([&] { return draftCount(drafts) == 1; }), "The cancellation draft was not saved.");
    PostMessageW(window, WM_COMMAND, onp::Open, 0);
    HWND prompt = nullptr;
    check(waitFor([&] {
              prompt = dialogFor(test.process.dwProcessId, L"Unsaved changes");
              return prompt != nullptr;
          }),
          "Opening another file did not ask about unsaved changes.");
    checkMessageAppearance(prompt);
    check(IsWindowVisible(GetDlgItem(prompt, IDYES)) && IsWindowVisible(GetDlgItem(prompt, IDNO)) &&
              IsWindowVisible(GetDlgItem(prompt, IDCANCEL)) &&
              LOWORD(SendMessageW(prompt, DM_GETDEFID, 0, 0)) == IDYES &&
              text(GetDlgItem(prompt, IDYES)) == L"&Save" && text(GetDlgItem(prompt, IDNO)) == L"&Discard",
          "The themed save prompt lost its Yes/No/Cancel actions or default action.");
    SendMessageW(prompt, WM_COMMAND, IDCANCEL, 0);
    check(text(editor) == pending && draftCount(drafts) == 1,
          "Cancelling a themed save prompt changed the current note or draft.");
    PostMessageW(window, WM_COMMAND, onp::Open, 0);
    check(waitFor([&] {
              prompt = dialogFor(test.process.dwProcessId, L"Unsaved changes");
              return prompt != nullptr;
          }),
          "The themed save prompt could not be reopened after cancellation.");
    SendMessageW(prompt, WM_COMMAND, IDNO, 0);
    HWND picker = nullptr;
    HWND cancel = nullptr;
    check(waitFor([&] {
              picker = dialogFor(test.process.dwProcessId, L"Open");
              cancel = GetDlgItem(picker, IDCANCEL);
              return picker && cancel && IsWindowEnabled(cancel);
          }),
          "The Open file picker did not appear.");
    check(draftCount(drafts) == 1, "Preparing to open a file deleted the current recovery draft.");
    PostMessageW(cancel, BM_CLICK, 0, 0);
    check(waitFor([&] { return !IsWindow(picker); }, 10000), "The Open file picker did not cancel.");
    check(text(editor) == pending && SendMessageW(editor, EM_GETMODIFY, 0, 0) != 0,
          "Cancelling the file picker changed the pending note.");
    test.crash();
    test.start(executable);
    window = mainWindow(test.process.dwProcessId);
    editor = GetDlgItem(window, 100);
    check(waitFor([&] { return text(editor) == pending; }), "Cancelling Open lost crash recovery.");

    PostMessageW(window, WM_COMMAND, onp::RecoverDraft, 0);
    check(waitFor([&] { return text(GetDlgItem(window, onp::AutoSaveSetting)) == L"No saved note"; }),
          "An empty recovery search did not provide nonmodal feedback.");
    check(dialogFor(test.process.dwProcessId, L"Recovery") == nullptr,
          "An empty recovery search opened an unnecessary modal message.");
    check(text(editor) == pending && draftCount(drafts) == 1,
          "An empty recovery search discarded the current note or its recovery draft.");

    const auto damaged = drafts / L"damaged.onp";
    {
        std::ofstream file(damaged, std::ios::binary);
        file << "Invalid recovery data";
    }
    PostMessageW(window, WM_COMMAND, onp::RecoverDraft, 0);
    acknowledge(test.process.dwProcessId, L"OpenNotepad");
    check(text(editor) == pending && draftCount(drafts) == 2,
          "A damaged recovery candidate changed the current note or deleted recovery data.");
    std::filesystem::remove(damaged);
    {
        onp::DraftStore observer(drafts);
        check(!observer.recover(), "A failed recovery released the current note's recovery lock.");
    }

    {
        onp::DraftStore other(drafts);
        other.save(onp::Document{}, L"Another saved note", false);
    }
    PostMessageW(window, WM_COMMAND, onp::RecoverDraft, 0);
    check(waitFor([&] {
              prompt = dialogFor(test.process.dwProcessId, L"Unsaved changes");
              return prompt != nullptr;
          }),
          "Recovering another note did not confirm pending changes.");
    SendMessageW(prompt, WM_COMMAND, IDCANCEL, 0);
    check(text(editor) == pending && draftCount(drafts) == 2,
          "Cancelling recovery changed either saved note.");
    PostMessageW(window, WM_COMMAND, onp::RecoverDraft, 0);
    check(waitFor([&] {
              prompt = dialogFor(test.process.dwProcessId, L"Unsaved changes");
              return prompt != nullptr;
          }),
          "Recovering another note could not be retried after cancellation.");
    SendMessageW(prompt, WM_COMMAND, IDNO, 0);
    check(waitFor([&] {
              return text(editor) == L"Another saved note" && draftCount(drafts) == 1 &&
                     SendMessageW(editor, EM_GETMODIFY, 0, 0) != 0;
          }),
          "Successful recovery did not replace only the explicitly discarded note.");
    {
        onp::DraftStore observer(drafts);
        check(!observer.recover(), "Recovering another note lost ownership of its recovery lock.");
    }
    test.crash();
    test.start(executable);
    window = mainWindow(test.process.dwProcessId);
    editor = GetDlgItem(window, 100);
    check(waitFor([&] { return text(editor) == L"Another saved note"; }),
          "Switching recovered notes lost the replacement note after a crash.");
    discardNew(window, test.process.dwProcessId);

    const auto path = test.folder / L"Missing during open.txt";
    onp::Document source;
    source.save(path, L"Original");
    test.crash();
    test.start(executable, path);
    window = mainWindow(test.process.dwProcessId);
    editor = GetDlgItem(window, 100);
    check(waitFor([&] {
              return text(editor) == L"Original" && (GetWindowLongPtrW(editor, GWL_STYLE) & ES_READONLY) == 0;
          }),
          "The failed-open sample did not finish opening.");
    std::filesystem::remove(path);
    SendMessageW(editor, EM_SETSEL, 0, -1);
    SendMessageW(editor, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(pending.c_str()));
    check(waitFor([&] { return draftCount(drafts) == 1; }), "The missing original did not retain a draft.");
    PostMessageW(window, WM_COMMAND, onp::RecentFirst, 0);
    check(waitFor([&] {
              prompt = dialogFor(test.process.dwProcessId, L"Unsaved changes");
              return prompt != nullptr;
          }),
          "Reopening a missing file did not confirm pending changes.");
    SendMessageW(prompt, WM_COMMAND, IDNO, 0);
    acknowledge(test.process.dwProcessId, L"OpenNotepad");
    check(text(editor) == pending && draftCount(drafts) == 1,
          "A failed open deleted the current note's recovery draft.");
    test.crash();
    test.start(executable);
    window = mainWindow(test.process.dwProcessId);
    editor = GetDlgItem(window, 100);
    check(waitFor([&] { return text(editor) == pending; }), "A failed open lost crash recovery.");
}

void interruptedClosePaths(const std::wstring &executable) {
    TestProcess test;
    test.start(executable);
    const auto window = mainWindow(test.process.dwProcessId);
    const auto editor = GetDlgItem(window, 100);
    const std::wstring pending = L"Keep this note when closing is cancelled";
    SendMessageW(editor, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(pending.c_str()));
    const auto drafts = test.data / L"drafts";
    check(waitFor([&] { return draftCount(drafts) == 1; }), "The interrupted-close draft was not saved.");
    SendMessageW(window, WM_COMMAND, onp::AutoSaveSetting, 0);
    const auto preferences = test.data / L"settings.ini";
    check(SetFileAttributesW(preferences.c_str(), FILE_ATTRIBUTE_READONLY) != FALSE,
          "The interrupted-close preferences fixture could not be protected.");
    PostMessageW(window, WM_CLOSE, 0, 0);
    HWND prompt = nullptr;
    check(waitFor([&] {
              prompt = dialogFor(test.process.dwProcessId, L"Unsaved changes");
              return prompt != nullptr;
          }),
          "Closing with autosave disabled did not ask about pending changes.");
    SendMessageW(prompt, WM_COMMAND, IDNO, 0);
    check(waitFor([&] {
              prompt = dialogFor(test.process.dwProcessId, L"Preferences not saved");
              return prompt != nullptr;
          }),
          "Closing with blocked preferences did not report the failure.");
    check(draftCount(drafts) == 1, "Closing deleted the draft before all close confirmations completed.");
    SendMessageW(prompt, WM_COMMAND, IDNO, 0);
    check(IsWindow(window) && text(editor) == pending && draftCount(drafts) == 1,
          "Cancelling close after a preference failure lost the pending note's recovery data.");
    SetFileAttributesW(preferences.c_str(), FILE_ATTRIBUTE_NORMAL);

    PostMessageW(window, WM_QUERYENDSESSION, 0, 0);
    check(waitFor([&] {
              prompt = dialogFor(test.process.dwProcessId, L"Unsaved changes");
              return prompt != nullptr;
          }),
          "Shutdown query did not confirm pending changes.");
    SendMessageW(prompt, WM_COMMAND, IDNO, 0);
    check(draftCount(drafts) == 1, "A shutdown query discarded recovery before shutdown was confirmed.");
    SendMessageW(window, WM_ENDSESSION, FALSE, 0);
    check(IsWindow(window) && text(editor) == pending && draftCount(drafts) == 1,
          "A cancelled shutdown lost the pending note's recovery data.");

    PostMessageW(window, WM_QUERYENDSESSION, 0, 0);
    check(waitFor([&] {
              prompt = dialogFor(test.process.dwProcessId, L"Unsaved changes");
              return prompt != nullptr;
          }),
          "A cancelled shutdown prevented another shutdown confirmation.");
    SendMessageW(prompt, WM_COMMAND, IDNO, 0);
    SendMessageW(window, WM_ENDSESSION, TRUE, 0);
    check(draftCount(drafts) == 0, "Confirmed shutdown did not discard the explicitly rejected draft.");

    SendMessageW(window, WM_COMMAND, onp::AutoSaveSetting, 0);
    check(waitFor([&] { return draftCount(drafts) == 1; }), "The close test draft could not be recreated.");
    SendMessageW(window, WM_COMMAND, onp::AutoSaveSetting, 0);
    PostMessageW(window, WM_CLOSE, 0, 0);
    check(waitFor([&] {
              prompt = dialogFor(test.process.dwProcessId, L"Unsaved changes");
              return prompt != nullptr;
          }),
          "The final close did not confirm pending changes.");
    SendMessageW(prompt, WM_COMMAND, IDNO, 0);
    check(WaitForSingleObject(test.process.hProcess, 5000) == WAIT_OBJECT_0 && draftCount(drafts) == 0,
          "Successful close did not remove only the explicitly discarded draft.");
}

void checkLayout(HWND window, HWND editor) {
    RECT client{}, bounds{}, textBounds{};
    GetClientRect(window, &client);
    GetWindowRect(editor, &bounds);
    MapWindowPoints(nullptr, window, reinterpret_cast<POINT *>(&bounds), 2);
    const HDC dc = GetDC(window);
    const int dpi = GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(window, dc);
    check(bounds.left == 0 && bounds.right == client.right, "Editor must fill the window width.");
    check(bounds.top > 0 && bounds.top <= MulDiv(40, dpi, 96), "Toolbar takes too much vertical space.");
    check(client.bottom - bounds.bottom >= 0 && client.bottom - bounds.bottom <= MulDiv(24, dpi, 96),
          "Editor must extend to the compact status bar.");
    SendMessageW(editor, EM_GETRECT, 0, reinterpret_cast<LPARAM>(&textBounds));
    check(textBounds.left <= MulDiv(6, dpi, 96) && textBounds.top <= MulDiv(6, dpi, 96),
          "Text padding must stay minimal.");
    LONG previous = 0;
    for (const int id : {onp::File, onp::Open, onp::Reading, onp::Pin, onp::Save, onp::Undo, onp::Redo,
                         onp::Preferences, onp::Minimize, onp::Maximize, onp::CloseWindow}) {
        RECT button{};
        GetWindowRect(GetDlgItem(window, id), &button);
        MapWindowPoints(nullptr, window, reinterpret_cast<POINT *>(&button), 2);
        check(button.left >= previous && button.right <= client.right && button.bottom <= bounds.top,
              "Toolbar controls overlap or extend outside the window.");
        if (id == onp::File || id == onp::Open || id == onp::Reading || id == onp::Pin || id == onp::Save ||
            id == onp::Undo || id == onp::Redo)
            check(button.right - button.left == MulDiv(36, dpi, 96),
                  "Toolbar actions lost their consistent, comfortably sized hit areas.");
        previous = button.right;
    }
    RECT autosave{};
    GetWindowRect(GetDlgItem(window, onp::AutoSaveSetting), &autosave);
    MapWindowPoints(nullptr, window, reinterpret_cast<POINT *>(&autosave), 2);
    check(autosave.left >= 0 && autosave.right <= client.right && autosave.top >= bounds.bottom &&
              autosave.bottom <= client.bottom,
          "Autosave status overlaps the editor or window edge.");
    RECT frame{};
    GetWindowRect(window, &frame);
    POINT origin{};
    ClientToScreen(window, &origin);
    check(origin.y - frame.top < MulDiv(12, dpi, 96), "A duplicate native title bar is visible.");
}

void checkMessageAppearance(HWND dialog) {
    HIGHCONTRASTW contrast{sizeof(contrast), 0, nullptr};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
    BOOL dark = FALSE;
    if (!(contrast.dwFlags & HCF_HIGHCONTRASTON) &&
        SUCCEEDED(DwmGetWindowAttribute(dialog, 20, &dark, sizeof(dark))))
        check(dark != FALSE, "A themed application message has a light title bar.");
    const auto body = GetDlgItem(dialog, IDC_MESSAGE_TEXT);
    check(body != nullptr, "An application message used an unthemed system message box.");
    wchar_t bodyClass[32]{};
    GetClassNameW(body, bodyClass, 32);
    check(_wcsicmp(bodyClass, L"Static") == 0 &&
              (GetWindowLongPtrW(body, GWL_STYLE) & (WS_BORDER | WS_VSCROLL | WS_TABSTOP)) == 0 &&
              (GetWindowLongPtrW(body, GWL_EXSTYLE) & WS_EX_CLIENTEDGE) == 0 &&
              (GetWindowLongPtrW(GetDlgItem(dialog, IDC_MESSAGE_DETAILS), GWL_STYLE) & WS_VISIBLE) == 0,
          "A short application message looks like an editable, bordered or scrolling input.");
    RECT client{}, bounds{};
    GetClientRect(dialog, &client);
    GetWindowRect(body, &bounds);
    MapWindowPoints(nullptr, dialog, reinterpret_cast<POINT *>(&bounds), 2);
    check(bounds.left >= 0 && bounds.top >= 0 && bounds.right <= client.right &&
              bounds.bottom <= client.bottom && bounds.bottom > bounds.top,
          "The themed message body is clipped outside its dialog.");
    const auto defaultId = LOWORD(SendMessageW(dialog, DM_GETDEFID, 0, 0));
    check(defaultId && IsWindowVisible(GetDlgItem(dialog, defaultId)),
          "The themed message does not have a visible default action.");
}

void checkAppearanceResources(HWND window, HANDLE process) {
    SendMessageW(window, WM_COMMAND, onp::ZoomIn, 0);
    SendMessageW(window, WM_COMMAND, onp::ZoomOut, 0);
    const auto before = GetGuiResources(process, GR_GDIOBJECTS);
    check(before > 0, "The typography resource test could not read the application's GDI objects.");
    for (int pass = 0; pass < 20; ++pass) {
        SendMessageW(window, WM_COMMAND, onp::ZoomIn, 0);
        SendMessageW(window, WM_COMMAND, onp::ZoomOut, 0);
    }
    check(GetGuiResources(process, GR_GDIOBJECTS) <= before + 2,
          "Repeated appearance changes leaked title or icon font resources.");
}

void checkDialogAppearance(HWND dialog) {
    HIGHCONTRASTW contrast{sizeof(contrast), 0, nullptr};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
    if (contrast.dwFlags & HCF_HIGHCONTRASTON)
        return;
    BOOL dark = FALSE;
    if (SUCCEEDED(DwmGetWindowAttribute(dialog, 20, &dark, sizeof(dark))))
        check(dark != FALSE, "A custom dark dialog has a mismatched light title bar.");
}

struct RemoteScrollPoint {
    HANDLE process;
    void *memory;
    explicit RemoteScrollPoint(HANDLE handle)
        : process(handle),
          memory(VirtualAllocEx(handle, nullptr, sizeof(POINT), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)) {
        if (!memory)
            throw std::runtime_error("Could not allocate a remote scroll-point fixture.");
    }
    ~RemoteScrollPoint() {
        VirtualFreeEx(process, memory, 0, MEM_RELEASE);
    }
    RemoteScrollPoint(const RemoteScrollPoint &) = delete;
    RemoteScrollPoint &operator=(const RemoteScrollPoint &) = delete;
    POINT get(HWND editor) const {
        POINT point{};
        SendMessageW(editor, EM_GETSCROLLPOS, 0, reinterpret_cast<LPARAM>(memory));
        if (!ReadProcessMemory(process, memory, &point, sizeof(point), nullptr))
            throw std::runtime_error("Could not read the editor's scroll point.");
        return point;
    }
    void set(HWND editor, POINT point) const {
        if (!WriteProcessMemory(process, memory, &point, sizeof(point), nullptr))
            throw std::runtime_error("Could not write the editor's scroll point.");
        SendMessageW(editor, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(memory));
    }
};

void smoothScrolling(const std::wstring &executable) {
    TestProcess test;
    const auto path = test.folder / L"Scroll sample.txt";
    onp::Document source;
    std::wstring original;
    for (int line = 0; line < 1000; ++line)
        original += L"A readable line for smooth scrolling " + std::to_wstring(line) + L"\n";
    source.save(path, original);
    test.start(executable, path);
    const auto window = mainWindow(test.process.dwProcessId);
    const auto editor = GetDlgItem(window, 100);
    check(waitFor([&] {
              return text(editor) == original && (GetWindowLongPtrW(editor, GWL_STYLE) & ES_READONLY) == 0;
          }),
          "The smooth-scroll fixture did not finish opening.");
    RemoteScrollPoint scroll(test.process.hProcess);
    const auto preference = [&](bool enabled) {
        SendMessageW(window, WM_COMMAND, onp::Preferences, 0);
        HWND settings = nullptr;
        check(waitFor([&] {
                  settings = dialogFor(test.process.dwProcessId, L"Settings");
                  return settings && GetDlgItem(settings, IDC_SMOOTH_SCROLL);
              }),
              "Settings did not expose the smooth-scrolling preference.");
        const bool checked = IsDlgButtonChecked(settings, IDC_SMOOTH_SCROLL) == BST_CHECKED;
        if (checked != enabled)
            SendDlgItemMessageW(settings, IDC_SMOOTH_SCROLL, BM_CLICK, 0, 0);
        SendMessageW(settings, WM_COMMAND, IDC_DONE, 0);
        check(onp::Settings::load().smoothScroll == enabled,
              "The smooth-scrolling preference did not persist.");
    };
    RECT bounds{};
    GetWindowRect(editor, &bounds);
    const auto cursor = MAKELPARAM(bounds.left + 20, bounds.top + 20);
    const auto wheel = [&](int delta, WORD modifiers = 0) {
        SendMessageW(editor, WM_MOUSEWHEEL, MAKEWPARAM(modifiers, static_cast<WORD>(delta)), cursor);
    };
    const auto settleNative = [&] {
        UINT lines = 0;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
        if (lines)
            check(waitFor([&] { return scroll.get(editor).y > 0; }),
                  "The native wheel baseline did not begin scrolling.");
        auto previous = scroll.get(editor);
        auto stableSince = GetTickCount64();
        check(waitFor([&] {
                  const auto point = scroll.get(editor);
                  if (point.x != previous.x || point.y != previous.y) {
                      previous = point;
                      stableSince = GetTickCount64();
                  }
                  return GetTickCount64() - stableSince >= 200;
              }),
              "The native wheel baseline did not finish its own animation.");
    };
    preference(false);
    scroll.set(editor, {0, 0});
    wheel(-WHEEL_DELTA);
    settleNative();
    const auto native = scroll.get(editor);
    check(native.y >= 0, "Native scrolling returned an invalid position.");
    scroll.set(editor, {0, 0});
    preference(true);
    wheel(-WHEEL_DELTA);
    const auto initial = scroll.get(editor);
    BOOL animations = TRUE;
    const bool motion = SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0) && animations;
    check(initial.x == native.x && initial.y >= 0 && initial.y <= native.y &&
              (motion || initial.y == native.y),
          ("Smooth scrolling overshot or ignored the motion preference: native=" + std::to_string(native.x) +
           "," + std::to_string(native.y) + " initial=" + std::to_string(initial.x) + "," +
           std::to_string(initial.y) + " motion=" + std::to_string(motion))
              .c_str());
    const bool settled = waitFor([&] { return scroll.get(editor).y == native.y; });
    check(settled, ("Smooth scrolling did not settle: native=" + std::to_string(native.y) +
                    " actual=" + std::to_string(scroll.get(editor).y))
                       .c_str());
    if (native.y > 0) {
        preference(false);
        scroll.set(editor, {0, 0});
        for (int i = 0; i < 3; ++i)
            wheel(-WHEEL_DELTA);
        settleNative();
        const auto accumulated = scroll.get(editor);
        scroll.set(editor, {0, 0});
        preference(true);
        for (int i = 0; i < 3; ++i)
            wheel(-WHEEL_DELTA);
        check(waitFor([&] { return scroll.get(editor).y == accumulated.y; }),
              "Rapid wheel input lost or multiplied the native scroll distance.");
        scroll.set(editor, {0, 0});
        wheel(-WHEEL_DELTA);
        wheel(WHEEL_DELTA);
        check(waitFor([&] { return scroll.get(editor).y == 0; }),
              "Reversing the wheel retained a queued scroll in the old direction.");
        wheel(-WHEEL_DELTA);
        SendMessageW(editor, WM_VSCROLL, SB_BOTTOM, 0);
        const auto bottom = scroll.get(editor);
        Sleep(250);
        check(bottom.y > 0 && scroll.get(editor).y == bottom.y,
              "An animation fought a direct scrollbar operation.");
        wheel(-WHEEL_DELTA);
        Sleep(250);
        check(scroll.get(editor).y == bottom.y, "Scrolling beyond the bottom caused overscroll.");
        scroll.set(editor, {0, 0});
        wheel(WHEEL_DELTA);
        Sleep(250);
        check(scroll.get(editor).y == 0, "Scrolling beyond the top caused overscroll.");
        wheel(-WHEEL_DELTA);
        SendMessageW(editor, EM_SETSEL, 0, 0);
        SendMessageW(editor, EM_SCROLLCARET, 0, 0);
        const auto caret = scroll.get(editor);
        Sleep(250);
        check(scroll.get(editor).y == caret.y, "A scroll animation fought caret navigation.");
        scroll.set(editor, {0, 0});
        wheel(-WHEEL_DELTA);
        wheel(WHEEL_DELTA, MK_CONTROL);
        const auto zoomed = scroll.get(editor);
        Sleep(250);
        check(scroll.get(editor).y == zoomed.y, "Ctrl+wheel zoom left a stale scroll animation active.");
        wheel(-WHEEL_DELTA, MK_CONTROL);
    }
    preference(false);
    scroll.set(editor, {0, 0});
    for (int i = 0; i < 4; ++i)
        wheel(-WHEEL_DELTA / 4);
    settleNative();
    const auto precise = scroll.get(editor);
    scroll.set(editor, {0, 0});
    preference(true);
    for (int i = 0; i < 4; ++i)
        wheel(-WHEEL_DELTA / 4);
    settleNative();
    check(scroll.get(editor).y == precise.y, "Precision wheel input was reanimated or lost native deltas.");
    check(text(editor) == original && SendMessageW(editor, EM_GETMODIFY, 0, 0) == 0,
          "Smooth scrolling changed document text or its modified state.");
    check(onp::Document::open(path).originalBytes == source.originalBytes,
          "Smooth scrolling wrote to the document on disk.");
}

void textFidelity(const std::wstring &executable) {
    for (const auto &sample :
         {std::wstring(L"Tab\tForm feed\fEnd"), std::wstring(L"BOM \uFEFF Emoji \U0001F600")}) {
        TestProcess test;
        const auto path = test.folder / L"Unicode fidelity.txt";
        onp::Document document;
        document.save(path, sample);
        const auto originalBytes = document.originalBytes;
        test.start(executable, path);
        const auto window = mainWindow(test.process.dwProcessId);
        const auto editor = GetDlgItem(window, 100);
        check(waitFor([&] { return text(editor) == sample; }),
              "The editor changed supported plain-text Unicode characters while opening.");
        SendMessageW(editor, EM_SETMODIFY, TRUE, 0);
        PostMessageW(window, WM_COMMAND, onp::Save, 0);
        check(waitFor([&] { return SendMessageW(editor, EM_GETMODIFY, 0, 0) == 0; }) &&
                  onp::Document::open(path).originalBytes == originalBytes,
              "Saving unmodified Unicode text changed the original bytes.");
    }
    for (const auto &sample :
         {std::wstring(L"Line\u2028Paragraph\u2029End"), std::wstring(L"Object \uFFFC End"),
          std::wstring(L"Math \uFDD0\uFDEE\uFDDF End")}) {
        TestProcess test;
        const auto unsupported = test.folder / L"Unsupported Unicode.txt";
        const auto current = test.folder / L"Current.txt";
        onp::Document document;
        document.save(unsupported, sample);
        const auto original = document.originalBytes;
        onp::Document{}.save(current, L"Current note");
        onp::Settings settings;
        settings.autoSave = false;
        settings.remember(unsupported, 0);
        check(settings.save(), "The Unicode rejection fixture could not save its preferences.");
        test.start(executable, current);
        const auto window = mainWindow(test.process.dwProcessId);
        const auto editor = GetDlgItem(window, 100);
        check(waitFor([&] { return text(editor) == L"Current note"; }),
              "The existing note did not open for the Unicode rejection fixture.");
        SendMessageW(editor, EM_SETSEL, 0, -1);
        SendMessageW(editor, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"Keep my unsaved text"));
        PostMessageW(window, WM_COMMAND, onp::RecentFirst + 1, 0);
        HWND prompt = nullptr;
        check(waitFor([&] {
                  prompt = dialogFor(test.process.dwProcessId, L"Unsaved changes");
                  return prompt != nullptr;
              }),
              "Switching to an unsupported file bypassed the unsaved-note confirmation.");
        SendMessageW(prompt, WM_COMMAND, IDNO, 0);
        acknowledge(test.process.dwProcessId, L"OpenNotepad");
        check(text(editor) == L"Keep my unsaved text" && SendMessageW(editor, EM_GETMODIFY, 0, 0) != 0 &&
                  onp::Document::open(unsupported).originalBytes == original,
              "Rejecting a lossy Unicode import changed the current note or original bytes.");
        SendMessageW(editor, EM_UNDO, 0, 0);
        check(text(editor) == L"Current note",
              "A rejected Unicode import destroyed the existing undo history.");
        {
            onp::DraftStore candidate(test.data / L"drafts");
            candidate.save(onp::Document{}, sample, false);
        }
        PostMessageW(window, WM_COMMAND, onp::RecoverDraft, 0);
        acknowledge(test.process.dwProcessId, L"OpenNotepad");
        check(text(editor) == L"Current note" && draftCount(test.data / L"drafts") == 1,
              "A lossy recovery import replaced the current note or deleted its recovery file.");
    }
}

void editingRegressions(const std::wstring &executable) {
    TestProcess test;
    const auto path = test.folder / L"Editing regression.txt";
    onp::Document{}.save(path, L"Before");
    onp::Settings preferences;
    preferences.autoSave = false;
    check(preferences.save(), "The editing regression fixture could not save its preferences.");
    test.start(executable, path);
    const auto window = mainWindow(test.process.dwProcessId);
    const auto editor = GetDlgItem(window, 100);
    check(waitFor([&] { return text(editor) == L"Before"; }), "The editing regression file did not open.");
    for (const int action : {onp::ZoomIn, onp::Wrap, onp::SpacingAiry, onp::FontGeorgia}) {
        SendMessageW(editor, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"Before"));
        SendMessageW(editor, EM_EMPTYUNDOBUFFER, 0, 0);
        SendMessageW(editor, EM_SETSEL, 0, -1);
        SendMessageW(editor, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"After"));
        SendMessageW(window, WM_COMMAND, action, 0);
        SendMessageW(editor, EM_UNDO, 0, 0);
        check(text(editor) == L"Before",
              "A presentation change inserted an undo step instead of preserving text undo.");
        SendMessageW(editor, EM_REDO, 0, 0);
        check(text(editor) == L"After", "A presentation change destroyed the text redo history.");
    }
    check(onp::Document::open(path).text == L"Before", "Presentation changes wrote to the original file.");
}

void saveCleanupRegression(const std::wstring &executable) {
    TestProcess test;
    const auto path = test.folder / L"Save cleanup.txt";
    onp::Document source;
    source.save(path, L"Original");
    test.start(executable, path);
    const auto window = mainWindow(test.process.dwProcessId);
    const auto editor = GetDlgItem(window, 100);
    check(waitFor([&] { return text(editor) == L"Original"; }), "The save cleanup fixture did not open.");
    source.save(path, L"External change");
    SendMessageW(editor, EM_SETSEL, 0, -1);
    SendMessageW(editor, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"Saved text"));
    const auto drafts = test.data / L"drafts";
    check(waitFor([&] { return draftCount(drafts) == 1; }), "The save cleanup fixture did not keep a draft.");
    std::filesystem::path draft;
    for (const auto &entry : std::filesystem::directory_iterator(drafts))
        if (entry.path().extension() == L".onp")
            draft = entry.path();
    {
        LockedFile lock(draft);
        PostMessageW(window, WM_COMMAND, onp::Save, 0);
        HWND conflict = nullptr;
        check(waitFor([&] {
                  conflict = dialogFor(test.process.dwProcessId, L"File changed");
                  return conflict != nullptr;
              }),
              "The save cleanup fixture did not confirm an external conflict.");
        SendMessageW(conflict, WM_COMMAND, IDYES, 0);
        check(waitFor([&] {
                  return diskTextEquals(path, L"Saved text") &&
                         text(GetDlgItem(window, onp::AutoSaveSetting)) == L"Saved; recovery copy kept";
              }),
              "A completed document save was reported as failed when recovery cleanup was blocked.");
        check(SendMessageW(editor, EM_GETMODIFY, 0, 0) == 0 &&
                  text(window) == L"Save cleanup.txt - OpenNotepad" &&
                  dialogFor(test.process.dwProcessId, L"OpenNotepad") == nullptr,
              "Recovery cleanup failure left a misleading dirty title or blocking save error.");
    }
    SendMessageW(window, WM_COMMAND, onp::Save, 0);
    check(draftCount(drafts) == 0 && diskTextEquals(path, L"Saved text") &&
              text(GetDlgItem(window, onp::AutoSaveSetting)) != L"Saved; recovery copy kept",
          "Retrying save did not remove the retained recovery copy after its lock was released.");
}

void keyboardReadiness(const std::wstring &executable) {
    TestProcess test;
    const auto path = test.folder / L"Keyboard readiness.txt";
    onp::Document{}.save(path, L"Keyboard one Keyboard two");
    onp::Settings settings;
    settings.autoSave = false;
    settings.defaultPromptShown = true;
    check(settings.save(), "The keyboard fixture could not save its preferences.");
    test.start(executable, path, true);
    const auto window = mainWindow(test.process.dwProcessId);
    const auto editor = GetDlgItem(window, 100);
    check(waitFor([&] { return text(editor) == L"Keyboard one Keyboard two"; }),
          "The keyboard fixture did not open.");
    SendMessageW(window, WM_COMMAND, onp::Find, 0);
    const auto find = dialogFor(test.process.dwProcessId, L"Find and replace");
    check(find != nullptr, "The keyboard fixture could not open Find.");
    SendDlgItemMessageW(find, IDC_SEARCH, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"Keyboard"));
    PostMessageW(GetDlgItem(find, IDC_SEARCH), WM_KEYDOWN, VK_F3, 0);
    check(waitFor([&] {
              DWORD begin = 0, end = 0;
              SendMessageW(editor, EM_GETSEL, reinterpret_cast<WPARAM>(&begin),
                           reinterpret_cast<LPARAM>(&end));
              return begin == 0 && end == 8;
          }),
          "F3 ignored a newly typed search until Find next was clicked.");
    SendMessageW(editor, EM_SETSEL, 0, 0);
    SendDlgItemMessageW(find, IDC_FIND_NEXT, BM_CLICK, 0, 0);
    PostMessageW(GetDlgItem(find, IDC_SEARCH), WM_KEYDOWN, VK_F3, 0);
    check(waitFor([&] {
              DWORD begin = 0, end = 0;
              SendMessageW(editor, EM_GETSEL, reinterpret_cast<WPARAM>(&begin),
                           reinterpret_cast<LPARAM>(&end));
              return begin == 13 && end == 21;
          }),
          "Find swallowed the F3 application shortcut.");
    SendDlgItemMessageW(find, IDC_SEARCH, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"two"));
    PostMessageW(GetDlgItem(find, IDC_SEARCH), WM_KEYDOWN, VK_F3, 0);
    check(waitFor([&] {
              DWORD begin = 0, end = 0;
              SendMessageW(editor, EM_GETSEL, reinterpret_cast<WPARAM>(&begin),
                           reinterpret_cast<LPARAM>(&end));
              return begin == 22 && end == 25;
          }),
          "F3 kept searching an old query after the search field changed.");
    SendDlgItemMessageW(find, IDC_SEARCH, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"keyboard"));
    SendDlgItemMessageW(find, IDC_MATCH_CASE, BM_CLICK, 0, 0);
    PostMessageW(GetDlgItem(find, IDC_SEARCH), WM_KEYDOWN, VK_F3, 0);
    check(waitFor([&] { return text(GetDlgItem(find, IDC_FIND_STATUS)) == L"No matches"; }),
          "F3 ignored the current Match case option.");
    SendMessageW(find, WM_COMMAND, IDCANCEL, 0);
    check((GetWindowLongPtrW(editor, GWL_STYLE) & ES_READONLY) == 0,
          "Opening a file unexpectedly blocked typing in reading mode.");
    SendMessageW(editor, EM_SETSEL, 0, -1);
    SendMessageW(editor, WM_CHAR, L'K', 0);
    check(text(editor) == L"K", "Typing immediately after opening a file failed.");
    const auto save = GetDlgItem(window, onp::Save);
    SendMessageW(save, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(18, 18));
    SendMessageW(save, WM_LBUTTONUP, 0, MAKELPARAM(18, 18));
    check(waitFor([&] {
              GUITHREADINFO info{sizeof(info)};
              return GetGUIThreadInfo(GetWindowThreadProcessId(window, nullptr), &info) &&
                     info.hwndFocus == editor;
          }),
          "Clicking a toolbar action stranded typing focus on its button.");
    GUITHREADINFO focus{sizeof(focus)};
    check(GetGUIThreadInfo(GetWindowThreadProcessId(window, nullptr), &focus) != FALSE,
          "The keyboard fixture could not inspect typing focus.");
    PostMessageW(focus.hwndFocus, WM_CHAR, L'!', 0);
    check(waitFor([&] { return text(editor) == L"K!"; }),
          "Typing after clicking Save did not reach the document.");
    SendMessageW(window, WM_COMMAND, onp::Reading, 0);
    check((GetWindowLongPtrW(editor, GWL_STYLE) & ES_READONLY) != 0,
          "The optional read-only toggle did not protect typing.");
    PostMessageW(editor, WM_KEYDOWN, VK_ESCAPE, 0);
    check(waitFor([&] { return (GetWindowLongPtrW(editor, GWL_STYLE) & ES_READONLY) == 0; }),
          "Escape did not release the explicit read-only mode.");
}

void modalEditingSafety(const std::wstring &executable) {
    TestProcess test;
    const auto path = test.folder / L"Modal editing.txt";
    {
        std::ofstream file(path, std::ios::binary);
        file << "Alpha\r\nBeta\n";
    }
    onp::Settings settings;
    settings.autoSave = false;
    check(settings.save(), "The modal editing fixture could not save its preferences.");
    test.start(executable, path, true);
    const auto window = mainWindow(test.process.dwProcessId);
    const auto editor = GetDlgItem(window, 100);
    check(waitFor([&] { return text(editor) == L"Alpha\nBeta\n"; }),
          "The modal editing fixture did not open.");
    SendMessageW(window, WM_COMMAND, onp::Find, 0);
    const auto find = dialogFor(test.process.dwProcessId, L"Find and replace");
    check(find != nullptr, "The modal editing fixture could not open Find.");
    SendMessageW(window, WM_COMMAND, onp::Preferences, 0);
    const auto preferences = dialogFor(test.process.dwProcessId, L"Settings");
    check(preferences != nullptr, "The modal editing fixture could not open Settings.");
    SendDlgItemMessageW(find, IDC_SEARCH, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"Alpha"));
    SendDlgItemMessageW(find, IDC_REPLACEMENT, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"Changed"));
    SendDlgItemMessageW(find, IDC_REPLACE_ALL, BM_CLICK, 0, 0);
    check(text(editor) == L"Changed\nBeta\n", "The modal editing fixture did not apply its edit.");
    PostMessageW(window, WM_COMMAND, onp::Save, 0);
    HWND prompt = nullptr;
    check(waitFor([&] {
              prompt = dialogFor(test.process.dwProcessId, L"Line endings");
              return prompt != nullptr;
          }),
          "The modal editing fixture did not ask before normalizing line endings.");
    check(!IsWindowEnabled(find) && !IsWindowEnabled(preferences),
          "A save confirmation left modeless dialogs enabled to change its captured document.");
    SendMessageW(prompt, WM_COMMAND, IDNO, 0);
    check(waitFor([&] { return IsWindowEnabled(find) && IsWindowEnabled(preferences); }),
          "Cancelling a save confirmation did not restore modeless dialogs.");
    check(text(editor) == L"Changed\nBeta\n" && SendMessageW(editor, EM_GETMODIFY, 0, 0) != 0 &&
              onp::Document::open(path).mixedEndings && diskTextEquals(path, L"Alpha\nBeta\n"),
          "Cancelling the save confirmation changed the file or lost the pending edit.");
    EnableWindow(preferences, FALSE);
    PostMessageW(window, WM_COMMAND, onp::Save, 0);
    check(waitFor([&] {
              prompt = dialogFor(test.process.dwProcessId, L"Line endings");
              return prompt != nullptr;
          }),
          "Retrying the save did not show its confirmation.");
    check(!IsWindowEnabled(find) && !IsWindowEnabled(preferences),
          "Retrying a save did not keep modeless dialogs disabled.");
    SendMessageW(prompt, WM_COMMAND, IDYES, 0);
    check(waitFor([&] {
              return IsWindowEnabled(find) && !IsWindowEnabled(preferences) &&
                     diskTextEquals(path, L"Changed\nBeta\n") && !onp::Document::open(path).mixedEndings &&
                     SendMessageW(editor, EM_GETMODIFY, 0, 0) == 0;
          }),
          "Confirmed save lost text or re-enabled a previously disabled dialog.");
    for (const int command : {onp::SaveAs, onp::Open}) {
        PostMessageW(window, WM_COMMAND, command, 0);
        struct Picker {
            HWND owner;
            HWND window = nullptr;
        } picker{window};
        check(waitFor([&] {
                  if (IsWindowEnabled(window))
                      return false;
                  EnumThreadWindows(
                      GetWindowThreadProcessId(window, nullptr),
                      [](HWND candidate, LPARAM data) -> BOOL {
                          auto &picker = *reinterpret_cast<Picker *>(data);
                          wchar_t name[64]{};
                          GetClassNameW(candidate, name, 64);
                          if (GetWindow(candidate, GW_OWNER) == picker.owner &&
                              wcscmp(name, L"#32770") == 0 && IsWindowVisible(candidate) &&
                              IsWindowEnabled(candidate)) {
                              picker.window = candidate;
                              return FALSE;
                          }
                          return TRUE;
                      },
                      reinterpret_cast<LPARAM>(&picker));
                  return picker.window != nullptr;
              }),
              "The native file picker did not open.");
        check(!IsWindowEnabled(find) && !IsWindowEnabled(preferences),
              "A native file picker left a modeless editor dialog enabled.");
        PostMessageW(picker.window, WM_COMMAND, IDCANCEL, 0);
        check(waitFor([&] {
                  return !IsWindow(picker.window) && IsWindowEnabled(find) && !IsWindowEnabled(preferences);
              }),
              "Cancelling a native file picker did not restore prior dialog states.");
        check(diskTextEquals(path, L"Changed\nBeta\n") && text(editor) == L"Changed\nBeta\n",
              "Cancelling a native file picker changed the current document.");
    }
    EnableWindow(preferences, TRUE);
}

void edgeCases(const std::wstring &executable) {
    keyboardReadiness(executable);
    modalEditingSafety(executable);
    textFidelity(executable);
    editingRegressions(executable);
    saveCleanupRegression(executable);
    TestProcess test;
    const auto path = test.folder / L"Literal text.txt";
    const std::wstring literal = L"{\\rtf1\\ansi This must remain literal text, not formatted RTF.}";
    onp::Document document;
    document.save(path, literal);
    test.start(executable, path);
    const auto window = mainWindow(test.process.dwProcessId);
    const auto editor = GetDlgItem(window, 100);
    check(waitFor([&] { return text(editor) == literal; }),
          "Opening plain text interpreted an RTF-looking prefix instead of preserving literal characters.");
    SendMessageW(window, WM_COMMAND, onp::AutoSaveSetting, 0);
    const auto fontSize = [&] {
        CHARFORMAT2W format{};
        format.cbSize = sizeof(format);
        const auto memory = VirtualAllocEx(test.process.hProcess, nullptr, sizeof(format),
                                           MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!memory)
            throw std::runtime_error("Could not allocate the font-size fixture.");
        const bool written =
            WriteProcessMemory(test.process.hProcess, memory, &format, sizeof(format), nullptr) != FALSE;
        if (written)
            SendMessageW(editor, EM_GETCHARFORMAT, SCF_DEFAULT, reinterpret_cast<LPARAM>(memory));
        const bool read =
            written && ReadProcessMemory(test.process.hProcess, memory, &format, sizeof(format), nullptr);
        VirtualFreeEx(test.process.hProcess, memory, 0, MEM_RELEASE);
        if (!read)
            throw std::runtime_error("Could not read the font-size fixture.");
        return format.yHeight;
    };
    const auto wheel = [&](int delta) {
        SendMessageW(editor, WM_MOUSEWHEEL, MAKEWPARAM(MK_CONTROL, static_cast<WORD>(delta)), 0);
    };
    const auto initial = fontSize();
    wheel(0);
    check(fontSize() == initial, "A zero-delta Ctrl+wheel event changed the font size.");
    for (int i = 0; i < 3; ++i)
        wheel(WHEEL_DELTA / 4);
    check(fontSize() == initial, "Precision Ctrl+wheel zoomed before accumulating one wheel notch.");
    wheel(WHEEL_DELTA / 4);
    check(fontSize() == initial + 20, "Precision Ctrl+wheel lost its accumulated zoom notch.");
    wheel(-2 * WHEEL_DELTA);
    check(fontSize() == initial - 20, "A multi-notch Ctrl+wheel event lost part of its zoom distance.");
    wheel(WHEEL_DELTA);
    wheel(WHEEL_DELTA / 2);
    SendMessageW(editor, WM_KEYUP, VK_CONTROL, 0);
    wheel(WHEEL_DELTA / 2);
    check(fontSize() == initial, "Releasing Ctrl retained a partial zoom from a previous gesture.");
    wheel(WHEEL_DELTA / 2);
    check(fontSize() == initial + 20, "A new precision zoom gesture did not accumulate correctly.");
    wheel(-WHEEL_DELTA);
    const std::wstring wide(2000, L'W');
    SendMessageW(editor, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(wide.c_str()));
    SendMessageW(window, WM_COMMAND, onp::Wrap, 0);
    check(waitFor([&] { return (GetWindowLongPtrW(editor, GWL_STYLE) & WS_HSCROLL) != 0; }),
          "Disabling word wrap did not expose a horizontal scrollbar for a long line.");
    RemoteScrollPoint scroll(test.process.hProcess);
    SendMessageW(editor, WM_HSCROLL, SB_RIGHT, 0);
    check(scroll.get(editor).x > 0, "The horizontal scrollbar cannot reach off-screen text.");
    SendMessageW(window, WM_COMMAND, onp::Wrap, 0);
    check((GetWindowLongPtrW(editor, GWL_STYLE) & WS_HSCROLL) == 0,
          "Enabling word wrap left an unnecessary horizontal scrollbar visible.");
    check(text(editor) == wide && onp::Document::open(path).text == literal,
          "Changing zoom or word wrap altered document text or wrote to the original file.");
    document.save(path, L"External update");
    for (int attempt = 0; attempt < 3; ++attempt) {
        PostMessageW(window, WM_COMMAND, onp::Save, 0);
        HWND conflict = nullptr;
        check(waitFor([&] {
                  conflict = dialogFor(test.process.dwProcessId, L"File changed");
                  return conflict != nullptr;
              }),
              "Saving an external conflict did not offer a separate copy.");
        SendMessageW(conflict, WM_COMMAND, IDNO, 0);
        HWND picker = nullptr;
        check(waitFor([&] {
                  picker = dialogFor(test.process.dwProcessId, L"Save As");
                  return picker && IsWindowEnabled(GetDlgItem(picker, IDCANCEL));
              }),
              "Choosing a separate copy did not open Save As.");
        PostMessageW(GetDlgItem(picker, IDCANCEL), BM_CLICK, 0, 0);
        check(waitFor([&] { return !IsWindow(picker); }) && text(editor) == wide &&
                  onp::Document::open(path).text == L"External update",
              "Cancelling a conflict's Save As lost unsaved text or overwrote the external edit.");
    }
}

void defaultsGuide(const std::wstring &executable) {
    TestProcess test;
    const auto before = onp::Settings::fileAssociations();
    test.start(executable);
    const auto window = mainWindow(test.process.dwProcessId);
    const auto editor = GetDlgItem(window, 100);
    const std::wstring pending = L"Unsaved text while reviewing default apps";
    SendMessageW(editor, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(pending.c_str()));
    SendMessageW(window, WM_COMMAND, onp::DefaultApps, 0);
    HWND guide = nullptr;
    check(waitFor([&] {
              guide = dialogFor(test.process.dwProcessId, L"Default text files");
              return guide != nullptr;
          }),
          "The assisted default-file guide did not open.");
    checkDialogAppearance(guide);
    const auto list = GetDlgItem(guide, IDC_DEFAULT_LIST);
    check(ListView_GetItemCount(list) == 5,
          "The default-file guide did not start with only recommended types.");
    check(IsDlgButtonChecked(guide, IDC_DEFAULT_OPTIONAL) == BST_UNCHECKED,
          "Optional configuration and spreadsheet formats were selected by default.");
    check(text(GetDlgItem(guide, IDC_DEFAULT_INTRO)).find(L"never changes your defaults automatically") !=
              std::wstring::npos,
          "The guide incorrectly promises automatic or bulk default changes.");
    check(text(GetDlgItem(guide, IDC_DEFAULT_HINT)).find(L"No website or email links") != std::wstring::npos,
          "The guide does not explain that link protocols are excluded.");
    check(text(GetDlgItem(guide, IDC_DEFAULT_WINDOWS)) == L"Open Windows settings",
          "The primary action misrepresents the Windows confirmation step.");
    const auto current = onp::Settings::fileAssociations();
    size_t selected = 0;
    for (const auto &association : current)
        if (association.advice == onp::AssociationAdvice::Recommended && association.isDefault)
            ++selected;
    check(text(GetDlgItem(guide, IDC_DEFAULT_STATUS)) ==
              std::to_wstring(selected) + L" of 5 recommended file types currently use OpenNotepad",
          "The guide's summary does not match effective Windows associations.");
    SendDlgItemMessageW(guide, IDC_DEFAULT_OPTIONAL, BM_CLICK, 0, 0);
    check(ListView_GetItemCount(list) == 14, "Showing optional formats lost a registered file type.");
    SendDlgItemMessageW(guide, IDC_DEFAULT_REFRESH, BM_CLICK, 0, 0);
    check(ListView_GetItemCount(list) == 14, "Refreshing reset the selected format filter.");
    SendDlgItemMessageW(guide, IDC_DEFAULT_OPTIONAL, BM_CLICK, 0, 0);
    check(ListView_GetItemCount(list) == 5, "Hiding optional formats left nonrecommended types visible.");
    SendMessageW(window, WM_COMMAND, onp::DefaultApps, 0);
    check(dialogFor(test.process.dwProcessId, L"Default text files") == guide,
          "Reopening the guide created a duplicate window.");
    SetWindowPos(guide, nullptr, 0, 0, 640, 480, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    RECT client{};
    GetClientRect(guide, &client);
    for (const int id : {IDC_DEFAULT_INTRO, IDC_DEFAULT_STATUS, IDC_DEFAULT_LIST, IDC_DEFAULT_HINT,
                         IDC_DEFAULT_OPTIONAL, IDC_DEFAULT_WINDOWS, IDC_DEFAULT_REFRESH, IDCANCEL}) {
        RECT bounds{};
        GetWindowRect(GetDlgItem(guide, id), &bounds);
        MapWindowPoints(nullptr, guide, reinterpret_cast<POINT *>(&bounds), 2);
        check(bounds.left >= 0 && bounds.top >= 0 && bounds.right <= client.right &&
                  bounds.bottom <= client.bottom && bounds.right > bounds.left && bounds.bottom > bounds.top,
              "A default-file guide control was clipped after resizing.");
    }
    SendMessageW(guide, WM_ACTIVATE, WA_ACTIVE, 0);
    check(ListView_GetItemCount(list) == 5,
          "Returning from Windows Settings did not preserve the guide filter.");
    SendMessageW(guide, WM_COMMAND, IDCANCEL, 0);
    check(!IsWindow(guide), "The default-file guide did not close with its cancel command.");
    check(text(editor) == pending && SendMessageW(editor, EM_GETMODIFY, 0, 0) != 0,
          "Reviewing default apps changed or discarded pending document text.");
    const auto after = onp::Settings::fileAssociations();
    check(after.size() == before.size(), "The guide changed the supported association catalog.");
    // Friendly labels may resolve lazily; the ProgID identifies the effective Windows association.
    for (size_t i = 0; i < before.size(); ++i)
        check(before[i].isDefault == after[i].isDefault && before[i].currentProgId == after[i].currentProgId,
              "Reviewing the guide changed a Windows default without user confirmation.");
}

void dialogs(const std::wstring &executable) {
    TestProcess test;
    const auto path = test.folder / L"Dialog sample.txt";
    onp::Document source;
    source.save(path, L"Alpha alpha Alpha\nBeta");
    test.start(executable, path);
    const auto window = mainWindow(test.process.dwProcessId);
    const auto editor = GetDlgItem(window, 100);
    check(waitFor([&] { return text(editor) == L"Alpha alpha Alpha\nBeta"; }),
          "The dialog regression document did not finish opening.");
    SendMessageW(window, WM_COMMAND, onp::Reading, 0);
    SendMessageW(window, WM_COMMAND, onp::Find, 0);
    HWND find = nullptr;
    check(waitFor([&] {
              find = dialogFor(test.process.dwProcessId, L"Find and replace");
              return find != nullptr;
          }),
          "Find and replace did not open.");
    checkDialogAppearance(find);
    check(!IsWindowEnabled(GetDlgItem(find, IDC_REPLACE)) &&
              !IsWindowEnabled(GetDlgItem(find, IDC_REPLACE_ALL)) &&
              !IsWindowEnabled(GetDlgItem(find, IDC_REPLACEMENT)),
          "Reading mode did not disable replacement controls.");
    check(GetNextDlgTabItem(find, GetDlgItem(find, IDC_SEARCH), FALSE) == GetDlgItem(find, IDC_MATCH_CASE),
          "Keyboard navigation did not skip disabled replacement controls.");
    SendDlgItemMessageW(find, IDC_SEARCH, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"Alpha"));
    check(text(GetDlgItem(find, IDC_SEARCH)) == L"Alpha",
          "The search input did not accept its text.");
    SendMessageW(editor, EM_SETSEL, 0, 0);
    SendDlgItemMessageW(find, IDC_FIND_NEXT, BM_CLICK, 0, 0);
    DWORD begin = 0, end = 0;
    SendMessageW(editor, EM_GETSEL, reinterpret_cast<WPARAM>(&begin), reinterpret_cast<LPARAM>(&end));
    check(begin == 0 && end == 5, "Find next did not select its first match.");
    SendDlgItemMessageW(find, IDC_FIND_NEXT, BM_CLICK, 0, 0);
    SendMessageW(editor, EM_GETSEL, reinterpret_cast<WPARAM>(&begin), reinterpret_cast<LPARAM>(&end));
    check(begin == 6 && end == 11,
          "Case-insensitive find skipped a match.");
    SendMessageW(window, WM_COMMAND, onp::Reading, 0);
    check(IsWindowEnabled(GetDlgItem(find, IDC_REPLACE)) &&
              IsWindowEnabled(GetDlgItem(find, IDC_REPLACEMENT)),
          "Editing mode did not restore replacement controls.");
    check(GetNextDlgTabItem(find, GetDlgItem(find, IDC_SEARCH), FALSE) == GetDlgItem(find, IDC_REPLACEMENT),
          "Replacement input is missing from the keyboard tab order.");
    SendDlgItemMessageW(find, IDC_MATCH_CASE, BM_CLICK, 0, 0);
    check(IsDlgButtonChecked(find, IDC_MATCH_CASE) == BST_CHECKED,
          "The native Match case checkbox did not toggle.");
    SendDlgItemMessageW(find, IDC_REPLACEMENT, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"X"));
    SendMessageW(editor, EM_SETSEL, 0, 0);
    SendDlgItemMessageW(find, IDC_FIND_NEXT, BM_CLICK, 0, 0);
    SendDlgItemMessageW(find, IDC_REPLACE, BM_CLICK, 0, 0);
    check(text(editor) == L"X alpha Alpha\nBeta",
          "Replace changed the wrong match or ignored case matching.");
    PostMessageW(find, WM_COMMAND, MAKEWPARAM(IDC_REPLACE_ALL, BN_CLICKED), 0);
    check(waitFor([&] { return text(GetDlgItem(find, IDC_FIND_STATUS)) == L"1 replacement made."; }),
          "Replace all did not report its result inline.");
    check(dialogFor(test.process.dwProcessId, L"Replace all") == nullptr && IsWindowEnabled(find),
          "Replace all opened an unnecessary blocking message.");
    check(text(editor) == L"X alpha X\nBeta", "Replace all did not preserve nonmatching case.");
    SendDlgItemMessageW(find, IDC_SEARCH, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"Absent needle"));
    SendDlgItemMessageW(find, IDC_FIND_NEXT, BM_CLICK, 0, 0);
    check(text(GetDlgItem(find, IDC_FIND_STATUS)) == L"No matches" &&
              dialogFor(test.process.dwProcessId, L"Find") == nullptr && IsWindowEnabled(find),
          "An unsuccessful search did not stay inline and nonmodal.");
    SendDlgItemMessageW(find, IDC_SEARCH, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"X"));
    check(text(GetDlgItem(find, IDC_FIND_STATUS)).empty(),
          "Editing the search left stale result text visible.");
    SendMessageW(find, WM_COMMAND, IDCANCEL, 0);
    check(!IsWindow(find), "Find and replace did not close.");
    SendMessageW(window, WM_COMMAND, onp::Preferences, 0);
    HWND settings = nullptr;
    check(waitFor([&] {
              settings = dialogFor(test.process.dwProcessId, L"Settings");
              return settings != nullptr;
          }),
          "Settings did not open for dialog verification.");
    checkDialogAppearance(settings);
    const auto fonts = onp::Settings::fontNames();
    check(SendDlgItemMessageW(settings, IDC_FONTS, CB_GETCOUNT, 0, 0) == static_cast<LRESULT>(fonts.size()),
          "The font picker does not list all installed Windows families.");
    const auto selectedFont = static_cast<WPARAM>(fonts.size() - 1);
    const auto beforeFontChange = text(editor);
    SendDlgItemMessageW(settings, IDC_FONTS, CB_SETCURSEL, selectedFont, 0);
    SendMessageW(settings, WM_COMMAND, MAKEWPARAM(IDC_FONTS, CBN_SELCHANGE), 0);
    check(text(GetDlgItem(settings, IDC_FONTS)) == fonts.back(),
          "Selecting a system font chose a preset instead.");
    SendMessageW(window, WM_FONTCHANGE, 0, 0);
    SendMessageW(settings, WM_ACTIVATE, WA_ACTIVE, 0);
    check(SendDlgItemMessageW(settings, IDC_FONTS, CB_GETCOUNT, 0, 0) == static_cast<LRESULT>(fonts.size()) &&
              text(GetDlgItem(settings, IDC_FONTS)) == fonts.back(),
          "Refreshing Windows fonts lost an installed family or the selected font.");
    check(GetDlgItem(settings, IDC_WINDOWS_FONTS) != nullptr,
          "Settings does not offer the Windows font installation shortcut.");
    check(text(editor) == beforeFontChange, "Changing the font modified the document text.");
    SendMessageW(settings, WM_COMMAND, IDCANCEL, 0);
    check(!IsWindow(settings), "Settings did not close with Escape's cancel command.");
    PostMessageW(window, WM_COMMAND, onp::About, 0);
    HWND about = nullptr;
    check(waitFor([&] {
              about = dialogFor(test.process.dwProcessId, L"About OpenNotepad");
              return about != nullptr;
          }),
          "The themed About dialog did not open.");
    checkMessageAppearance(about);
    check(text(GetDlgItem(about, IDC_MESSAGE_TEXT)).find(L"MIT license") != std::wstring::npos,
          "The concise About message lost its license information.");
    SendMessageW(about, WM_CLOSE, 0, 0);
    check(waitFor([&] { return !IsWindow(about); }),
          "The themed OK-only message did not close with its window close command.");
    SendMessageW(window, WM_COMMAND, onp::Save, 0);
    SendMessageW(window, WM_CLOSE, 0, 0);
    check(WaitForSingleObject(test.process.hProcess, 5000) == WAIT_OBJECT_0,
          "The dialog regression window did not close.");
    check(onp::Settings::load().font == fonts.back(),
          "The selected system font did not persist after closing.");
}

} // namespace

int wmain(int argc, wchar_t **argv) {
    if (argc != 2 &&
        (argc != 3 || (wcscmp(argv[2], L"--dialogs") != 0 && wcscmp(argv[2], L"--failures") != 0 &&
                       wcscmp(argv[2], L"--defaults") != 0 && wcscmp(argv[2], L"--scroll") != 0 &&
                       wcscmp(argv[2], L"--edges") != 0)))
        return 2;
    try {
        if (argc == 3) {
            if (wcscmp(argv[2], L"--edges") == 0) {
                edgeCases(argv[1]);
                std::cout << checks << " edge-case checks passed.\n";
            } else if (wcscmp(argv[2], L"--scroll") == 0) {
                smoothScrolling(argv[1]);
                std::cout << checks << " smooth-scroll checks passed.\n";
            } else if (wcscmp(argv[2], L"--defaults") == 0) {
                defaultsGuide(argv[1]);
                std::cout << checks << " default-guide checks passed.\n";
            } else if (wcscmp(argv[2], L"--failures") == 0) {
                failurePaths(argv[1]);
                cancellationPaths(argv[1]);
                interruptedClosePaths(argv[1]);
                std::cout << checks << " failure-path checks passed.\n";
            } else {
                dialogs(argv[1]);
                std::cout << checks << " dialog checks passed.\n";
            }
            return 0;
        }
        TestProcess test;
        const auto file = test.folder / L"Reading sample.txt";
        const std::wstring original = L"Reading sample\n\nCafé, 漢字, and 😀.\nA final line.\n";
        onp::Document source;
        source.encoding = onp::Encoding::Utf8Bom;
        source.lineEnding = onp::LineEnding::Lf;
        source.save(file, original);
        auto command = L"\"" + std::wstring(argv[1]) + L"\" \"" + file.wstring() + L"\"";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESHOWWINDOW;
        startup.wShowWindow = SW_HIDE;
        check(CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup,
                             &test.process) != FALSE,
              "Application did not start.");
        WaitForInputIdle(test.process.hProcess, 10000);
        WindowSearch search{test.process.dwProcessId};
        HWND editor = nullptr;
        for (int attempt = 0; attempt < 100; ++attempt) {
            EnumWindows(findWindow, reinterpret_cast<LPARAM>(&search));
            editor = search.window ? GetDlgItem(search.window, 100) : nullptr;
            if (editor && text(editor) == original)
                break;
            Sleep(50);
        }
        check(editor != nullptr, "Editor window was not created.");
        checkLayout(search.window, editor);
        RECT titleClient{};
        GetClientRect(search.window, &titleClient);
        POINT titlePoint{(titleClient.right + 300) / 2, 12};
        ClientToScreen(search.window, &titlePoint);
        check(SendMessageW(search.window, WM_NCHITTEST, 0, MAKELPARAM(titlePoint.x, titlePoint.y)) ==
                  HTCAPTION,
              "The custom title bar cannot drag the window.");
        SendMessageW(search.window, WM_COMMAND, onp::Maximize, 0);
        Sleep(150);
        check(IsZoomed(search.window) != FALSE, "Maximize control did not maximize the window.");
        SendMessageW(search.window, WM_COMMAND, onp::Maximize, 0);
        for (const SIZE size : {SIZE{480, 320}, SIZE{960, 720}, SIZE{1440, 900}}) {
            check(SetWindowPos(search.window, nullptr, 0, 0, size.cx, size.cy,
                               SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE,
                  "Test window could not be resized.");
            checkLayout(search.window, editor);
        }
        check(text(editor) == original, "Opening changed the document text.");
        check(text(search.window) == file.filename().wstring() + L" - OpenNotepad",
              "The window caption contains broken separator characters.");
        check((GetWindowLongPtrW(editor, GWL_STYLE) & ES_READONLY) == 0,
              "Files should open ready for editing.");
        check(SendMessageW(editor, EM_GETMODIFY, 0, 0) == 0, "Opening a file must not mark it modified.");
        SendMessageW(search.window, WM_COMMAND, onp::Reading, 0);
        check((GetWindowLongPtrW(editor, GWL_STYLE) & ES_READONLY) != 0,
              "Explicit reading mode did not protect text.");
        SendMessageW(editor, WM_CHAR, L'X', 0);
        check(text(editor) == original, "Reading mode allowed typing.");

        SendMessageW(search.window, WM_COMMAND, onp::Reading, 0);
        check((GetWindowLongPtrW(editor, GWL_STYLE) & ES_READONLY) == 0, "Editing toggle did not work.");
        SendMessageW(search.window, WM_COMMAND, onp::FontGeorgia, 0);
        SendMessageW(search.window, WM_COMMAND, onp::SpacingAiry, 0);
        SendMessageW(search.window, WM_COMMAND, onp::ZoomIn, 0);
        checkAppearanceResources(search.window, test.process.hProcess);
        check(text(editor) == original, "Presentation controls changed text.");
        check(SendMessageW(editor, EM_GETMODIFY, 0, 0) == 0, "Presentation controls marked text modified.");
        checkLayout(search.window, editor);
        SendMessageW(search.window, WM_COMMAND, onp::Save, 0);
        check(onp::Document::open(file).originalBytes == source.originalBytes,
              "An unchanged UI save altered encoding or newlines.");

        SendMessageW(editor, EM_SETSEL, 0, -1);
        const std::wstring edited = L"Edited café 😀\r\nSecond line\r\n";
        SendMessageW(editor, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(edited.c_str()));
        check(SendMessageW(editor, EM_GETMODIFY, 0, 0) != 0, "Editing did not set the modified flag.");
        check(text(editor) == onp::normalizeNewlines(edited), "Text editing failed.");
        SendMessageW(editor, EM_UNDO, 0, 0);
        check(text(editor) == original, "Undo did not restore the original text.");
        SendMessageW(editor, EM_REDO, 0, 0);
        check(text(editor) == onp::normalizeNewlines(edited), "Redo did not restore the edit.");
        for (int attempt = 0; attempt < 40; ++attempt) {
            if (diskTextEquals(file, onp::normalizeNewlines(edited)))
                break;
            Sleep(100);
        }
        check(onp::Document::open(file).text == onp::normalizeNewlines(edited),
              "Autosave did not write the edited file.");
        check(SendMessageW(editor, EM_GETMODIFY, 0, 0) == 0, "Autosave did not clear the modified flag.");
        SendMessageW(search.window, WM_COMMAND, onp::Save, 0);
        const auto saved = onp::Document::open(file);
        check(saved.text == onp::normalizeNewlines(edited), "UI save lost text.");
        check(saved.encoding == onp::Encoding::Utf8Bom, "UI save lost UTF-8 BOM.");
        check(saved.lineEnding == onp::LineEnding::Lf, "UI save changed line endings.");
        check(SendMessageW(editor, EM_GETMODIFY, 0, 0) == 0, "Saving did not clear the modified flag.");

        {
            std::ofstream external(file, std::ios::binary | std::ios::trunc);
            external << "Other";
        }
        SendMessageW(editor, EM_SETSEL, 0, -1);
        SendMessageW(editor, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"Autosaved conflict"));
        const auto conflictDrafts = test.data / L"drafts";
        for (int attempt = 0; attempt < 40; ++attempt) {
            if (draftCount(conflictDrafts))
                break;
            Sleep(100);
        }
        check(draftCount(conflictDrafts) == 1, "An external conflict did not leave a recovery draft.");
        check(onp::Document::open(file).text == L"Other", "Autosave overwrote an external change.");
        check(SendMessageW(editor, EM_GETMODIFY, 0, 0) != 0, "A conflicted autosave must stay unsaved.");
        PostMessageW(search.window, WM_COMMAND, onp::Save, 0);
        HWND conflictPrompt = nullptr;
        check(waitFor([&] {
                  conflictPrompt = dialogFor(test.process.dwProcessId, L"File changed");
                  return conflictPrompt != nullptr;
              }),
              "Manual saving did not report the external conflict.");
        checkMessageAppearance(conflictPrompt);
        check(LOWORD(SendMessageW(conflictPrompt, DM_GETDEFID, 0, 0)) == IDCANCEL,
              "The external-change dialog lost its safe default Cancel action.");
        SendMessageW(conflictPrompt, WM_COMMAND, IDCANCEL, 0);
        check(onp::Document::open(file).text == L"Other" && text(editor) == L"Autosaved conflict" &&
                  SendMessageW(editor, EM_GETMODIFY, 0, 0) != 0,
              "Cancelling the themed conflict dialog overwrote text or discarded pending changes.");
        SendMessageW(search.window, WM_COMMAND, onp::Preferences, 0);
        HWND options = nullptr;
        for (int attempt = 0; attempt < 40 && !options; ++attempt) {
            options = dialogFor(test.process.dwProcessId, L"Settings");
            if (!options)
                Sleep(50);
        }
        check(options != nullptr, "Settings did not open.");
        check(IsDlgButtonChecked(options, IDC_AUTOSAVE) == BST_CHECKED,
              "Autosave should be enabled by default.");
        check(SendDlgItemMessageW(options, IDC_SIZES, CB_GETCOUNT, 0, 0) == 39,
              "Settings must include the full 10 to 48 point text size range.");
        RECT spacing{};
        GetWindowRect(GetDlgItem(options, IDC_SPACING), &spacing);
        check(spacing.right - spacing.left > 150, "Line spacing options are clipped.");
        SendMessageW(options, WM_COMMAND, IDC_DONE, 0);

        test.crash();
        test.start(argv[1]);
        search = WindowSearch{test.process.dwProcessId, mainWindow(test.process.dwProcessId)};
        editor = GetDlgItem(search.window, 100);
        check(waitFor([&] { return text(editor) == L"Autosaved conflict"; }),
              "Externally conflicted text was not recovered after a crash.");
        check(text(search.window).find(L"Untitled") == 0,
              "A recovered conflict must be detached from the externally changed file.");
        check(onp::Document::open(file).text == L"Other", "Recovery changed the external file.");

        PostMessageW(search.window, WM_COMMAND, onp::New, 0);
        for (int attempt = 0; attempt < 40; ++attempt) {
            const auto prompt = dialogFor(test.process.dwProcessId, L"Unsaved changes");
            if (prompt) {
                SendMessageW(prompt, WM_COMMAND, IDNO, 0);
                break;
            }
            Sleep(50);
        }
        check(text(editor).empty(), "New document did not clear a conflicted document.");

        SendMessageW(search.window, WM_COMMAND, onp::New, 0);
        check(text(editor).empty(), "New document did not clear the editor.");
        check((GetWindowLongPtrW(editor, GWL_STYLE) & ES_READONLY) == 0, "New documents must be editable.");
        check(SendMessageW(editor, EM_GETMODIFY, 0, 0) == 0, "New document must not begin modified.");
        SendMessageW(search.window, WM_COMMAND, onp::AutoSaveSetting, 0);
        SendMessageW(editor, WM_CHAR, L'O', 0);
        Sleep(1400);
        const auto drafts = test.data / L"drafts";
        check(draftCount(drafts) == 0, "Disabled autosave still wrote a draft.");
        SendMessageW(search.window, WM_COMMAND, onp::AutoSaveSetting, 0);
        SendMessageW(editor, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"\r\nRecover me after a crash"));
        for (int attempt = 0; attempt < 60; ++attempt) {
            if (draftCount(drafts))
                break;
            Sleep(100);
        }
        check(draftCount(drafts) == 1, "Autosave did not create a recovery draft.");
        TerminateProcess(test.process.hProcess, 0);
        WaitForSingleObject(test.process.hProcess, 3000);
        CloseHandle(test.process.hProcess);
        CloseHandle(test.process.hThread);
        test.process = {};
        STARTUPINFOW restart{};
        restart.cb = sizeof(restart);
        restart.dwFlags = STARTF_USESHOWWINDOW;
        restart.wShowWindow = SW_HIDE;
        auto restartedCommand = L"\"" + std::wstring(argv[1]) + L"\"";
        check(CreateProcessW(nullptr, restartedCommand.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                             &restart, &test.process) != FALSE,
              "Application did not restart for recovery.");
        WaitForInputIdle(test.process.hProcess, 10000);
        WindowSearch recoveredSearch{test.process.dwProcessId};
        HWND recoveredEditor = nullptr;
        for (int attempt = 0; attempt < 100; ++attempt) {
            EnumWindows(findWindow, reinterpret_cast<LPARAM>(&recoveredSearch));
            recoveredEditor = recoveredSearch.window ? GetDlgItem(recoveredSearch.window, 100) : nullptr;
            if (recoveredEditor && text(recoveredEditor).find(L"Recover me") != std::wstring::npos)
                break;
            Sleep(50);
        }
        check(recoveredEditor != nullptr, "Recovered editor was not created.");
        check(text(recoveredEditor).find(L"Recover me") != std::wstring::npos,
              "Draft text was not recovered.");
        check(SendMessageW(recoveredEditor, EM_GETMODIFY, 0, 0) != 0, "Recovered text must stay unsaved.");
        check((GetWindowLongPtrW(recoveredEditor, GWL_STYLE) & ES_READONLY) == 0,
              "Recovered drafts must be editable.");
        check(text(recoveredSearch.window).find(L"Untitled") == 0, "An unnamed recovery gained a file path.");
        SendMessageW(recoveredSearch.window, WM_CLOSE, 0, 0);
        check(WaitForSingleObject(test.process.hProcess, 5000) == WAIT_OBJECT_0,
              "Closing an autosaved unnamed note did not finish.");
        check(draftCount(drafts) == 1, "Closing an unnamed note removed its saved draft.");
        test.crash();
        test.start(argv[1]);
        auto window = mainWindow(test.process.dwProcessId);
        editor = GetDlgItem(window, 100);
        check(waitFor([&] { return text(editor).find(L"Recover me") != std::wstring::npos; }),
              "A clean close lost an unnamed note.");
        discardNew(window, test.process.dwProcessId);
        check(draftCount(drafts) == 0, "Explicit discard did not remove the selected draft.");

        const auto mixedFile = test.folder / L"Mixed endings.txt";
        {
            std::ofstream output(mixedFile, std::ios::binary);
            output << "First\r\nSecond\n";
        }
        test.crash();
        test.start(argv[1], mixedFile);
        window = mainWindow(test.process.dwProcessId);
        editor = GetDlgItem(window, 100);
        check(waitFor([&] {
                  return text(editor) == L"First\nSecond\n" &&
                         (GetWindowLongPtrW(editor, GWL_STYLE) & ES_READONLY) == 0 &&
                         text(window) == mixedFile.filename().wstring() + L" - OpenNotepad";
              }),
              "Mixed-ending sample did not open.");
        SendMessageW(editor, EM_SETSEL, 0, -1);
        SendMessageW(editor, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"Recovered named 😀\r\n"));
        check(text(editor) == L"Recovered named 😀\n", "The named-recovery edit was not applied.");
        check(waitFor([&] {
                  return draftCount(drafts) == 1 &&
                         text(GetDlgItem(window, onp::AutoSaveSetting)) == L"Save paused";
              }),
              "Mixed endings did not finish retaining a draft before the simulated crash.");
        check(onp::Document::open(mixedFile).mixedEndings, "Autosave normalized mixed endings silently.");
        test.crash();
        test.start(argv[1]);
        window = mainWindow(test.process.dwProcessId);
        editor = GetDlgItem(window, 100);
        check(waitFor([&] { return text(editor) == L"Recovered named 😀\n"; }),
              "Named recovery returned the original instead of edited text.");
        check(text(window).find(L"Mixed endings.txt") == 0, "An unchanged named recovery lost its path.");
        PostMessageW(window, WM_COMMAND, onp::Save, 0);
        HWND endingsPrompt = nullptr;
        check(waitFor([&] {
                  endingsPrompt = dialogFor(test.process.dwProcessId, L"Line endings");
                  return endingsPrompt != nullptr;
              }),
              "Manual save did not confirm mixed endings.");
        Sleep(1400);
        check(onp::Document::open(mixedFile).mixedEndings, "Autosave ran during a manual save confirmation.");
        SendMessageW(endingsPrompt, WM_COMMAND, IDNO, 0);
        check(SendMessageW(editor, EM_GETMODIFY, 0, 0) != 0, "Cancelled saving lost the modified state.");
        discardNew(window, test.process.dwProcessId);

        const auto promptFile = test.folder / L"Prompt.txt";
        onp::Document baseline;
        baseline.save(promptFile, L"Before prompt");
        test.crash();
        test.start(argv[1], promptFile);
        window = mainWindow(test.process.dwProcessId);
        editor = GetDlgItem(window, 100);
        check(waitFor([&] { return text(editor) == L"Before prompt"; }), "Prompt sample did not open.");
        SendMessageW(editor, EM_SETSEL, 0, -1);
        SendMessageW(editor, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"After prompt"));
        PostMessageW(window, WM_COMMAND, onp::New, 0);
        HWND discardPrompt = nullptr;
        check(waitFor([&] {
                  discardPrompt = dialogFor(test.process.dwProcessId, L"Unsaved changes");
                  return discardPrompt != nullptr;
              }),
              "Discard confirmation did not open.");
        Sleep(1400);
        check(onp::Document::open(promptFile).text == L"Before prompt",
              "Autosave changed a file while the user was deciding whether to discard.");
        check(draftCount(drafts) == 0, "Autosave wrote a draft while discard confirmation was open.");
        SendMessageW(discardPrompt, WM_COMMAND, IDCANCEL, 0);
        check(text(editor) == L"After prompt", "Cancel discarded pending text.");
        check(waitFor([&] { return diskTextEquals(promptFile, L"After prompt"); }),
              "Autosave did not resume after a cancelled confirmation.");

        SendMessageW(window, WM_COMMAND, onp::New, 0);
        SendMessageW(editor, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"First independent note"));
        check(waitFor([&] { return draftCount(drafts) == 1; }), "First independent note was not saved.");
        {
            TestProcess second;
            second.data = test.data;
            second.start(argv[1]);
            const auto secondWindow = mainWindow(second.process.dwProcessId);
            const auto secondEditor = GetDlgItem(secondWindow, 100);
            check(text(secondEditor).empty(), "A second window stole an active note's draft.");
            SendMessageW(secondEditor, EM_REPLACESEL, TRUE,
                         reinterpret_cast<LPARAM>(L"Second independent note"));
            check(waitFor([&] { return draftCount(drafts) == 2; }),
                  "Two windows did not create separate drafts.");
            test.crash();
            test.start(argv[1]);
            window = mainWindow(test.process.dwProcessId);
            editor = GetDlgItem(window, 100);
            check(waitFor([&] { return text(editor) == L"First independent note"; }),
                  "A restarted window recovered another window's active note.");
            SendMessageW(secondWindow, WM_CLOSE, 0, 0);
            check(WaitForSingleObject(second.process.hProcess, 5000) == WAIT_OBJECT_0,
                  "The second independent window did not close.");
        }
        discardNew(window, test.process.dwProcessId);
        check(draftCount(drafts) == 1, "Discarding one window removed a different saved note.");
        SendMessageW(window, WM_COMMAND, onp::RecoverDraft, 0);
        check(waitFor([&] { return text(editor) == L"Second independent note"; }),
              "Recover saved note did not reach a remaining draft.");
        discardNew(window, test.process.dwProcessId);

        test.crash();
        test.start(argv[1], promptFile);
        window = mainWindow(test.process.dwProcessId);
        editor = GetDlgItem(window, 100);
        check(waitFor([&] { return text(editor) == L"After prompt"; }), "History sample did not reopen.");
        PostMessageW(window, WM_COMMAND, onp::ClearHistory, 0);
        check(waitFor([&] { return text(GetDlgItem(window, onp::AutoSaveSetting)) == L"History cleared"; }),
              "History clearing did not report its result inline.");
        check(dialogFor(test.process.dwProcessId, L"OpenNotepad") == nullptr && IsWindowEnabled(window),
              "History clearing opened an unnecessary blocking message.");
        const bool previousAutosave = onp::Settings::load().autoSave;
        SendMessageW(window, WM_COMMAND, onp::AutoSaveSetting, 0);
        check(onp::Settings::load().autoSave == previousAutosave &&
                  text(GetDlgItem(window, onp::AutoSaveSetting)) != L"History cleared",
              "Dismissing a status notice unexpectedly changed autosave.");
        SendMessageW(window, WM_CLOSE, 0, 0);
        check(WaitForSingleObject(test.process.hProcess, 5000) == WAIT_OBJECT_0,
              "The history test window did not close.");
        check(onp::Settings::load().recent.empty(), "Closing a window restored explicitly cleared history.");
        test.crash();
        test.start(argv[1], {}, true);
        window = mainWindow(test.process.dwProcessId);
        check(waitFor([&] { return onp::Settings::load().defaultPromptShown; }),
              "Quiet first launch did not persist its state.");
        check(dialogFor(test.process.dwProcessId, L"Make OpenNotepad your default?") == nullptr &&
                  dialogFor(test.process.dwProcessId, L"Default text files") == nullptr &&
                  IsWindowEnabled(window),
              "Startup interrupted the editor with an unsolicited default-app prompt.");
        check(onp::Settings::load().defaultPromptShown, "The first-launch decision was not saved.");
        SendMessageW(window, WM_CLOSE, 0, 0);
        check(WaitForSingleObject(test.process.hProcess, 5000) == WAIT_OBJECT_0,
              "First-launch test did not close.");
        test.crash();
        test.start(argv[1], {}, true);
        window = mainWindow(test.process.dwProcessId);
        check(dialogFor(test.process.dwProcessId, L"Make OpenNotepad your default?") == nullptr,
              "The default-app offer repeated after it had been dismissed.");
        const auto preferenceFile = test.data / L"settings.ini";
        const auto preferenceBytes = onp::Document::open(preferenceFile).originalBytes;
        check(SetFileAttributesW(preferenceFile.c_str(), FILE_ATTRIBUTE_READONLY) != FALSE,
              "Preference failure fixture could not be protected.");
        SendMessageW(window, WM_COMMAND, onp::AutoSaveSetting, 0);
        check(text(GetDlgItem(window, onp::AutoSaveSetting)) == L"Settings not saved",
              "A preference write failure was silently ignored.");
        PostMessageW(window, WM_CLOSE, 0, 0);
        HWND preferencePrompt = nullptr;
        check(waitFor([&] {
                  preferencePrompt = dialogFor(test.process.dwProcessId, L"Preferences not saved");
                  return preferencePrompt != nullptr;
              }),
              "Closing did not report failed preferences.");
        PostMessageW(preferencePrompt, WM_COMMAND, IDNO, 0);
        check(waitFor([&] { return !IsWindow(preferencePrompt); }) && IsWindow(window),
              "Cancelling close after a preference failure did not keep the app open.");
        SetFileAttributesW(preferenceFile.c_str(), FILE_ATTRIBUTE_NORMAL);
        check(onp::Document::open(preferenceFile).originalBytes == preferenceBytes,
              "A failed UI preference save changed the previous settings.");
        SendMessageW(window, WM_COMMAND, onp::AutoSaveSetting, 0);
        check(text(GetDlgItem(window, onp::AutoSaveSetting)) != L"Settings not saved",
              "Preference saving did not recover after the write failure was resolved.");
        std::cout << checks << " UI checks passed.\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "UI check " << checks << " failed: " << error.what() << '\n';
        return 1;
    }
}
