#include "commands.h"
#include "document.h"
#include "resource.h"
#include "settings.h"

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
    void start(const std::wstring &executable, const std::filesystem::path &file = {}) {
        SetEnvironmentVariableW(L"OPENNOTEPAD_DATA_DIR", data.c_str());
        auto command = L"\"" + executable + L"\"";
        if (!file.empty())
            command += L" \"" + file.wstring() + L"\"";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESHOWWINDOW;
        startup.wShowWindow = SW_HIDE;
        check(CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup,
                             &process) != FALSE,
              "Application did not start.");
        WaitForInputIdle(process.hProcess, 10000);
    }
    ~TestProcess() {
        crash();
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
    if (pid == search.pid && (search.title ? wcscmp(name, L"#32770") == 0 && wcscmp(title, search.title) == 0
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

} // namespace

int wmain(int argc, wchar_t **argv) {
    if (argc != 2)
        return 2;
    try {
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
        check((GetWindowLongPtrW(editor, GWL_STYLE) & ES_READONLY) != 0,
              "Files should open in reading mode.");
        check(SendMessageW(editor, EM_GETMODIFY, 0, 0) == 0, "Opening a file must not mark it modified.");
        SendMessageW(editor, WM_CHAR, L'X', 0);
        check(text(editor) == original, "Reading mode allowed typing.");

        SendMessageW(search.window, WM_COMMAND, onp::Reading, 0);
        check((GetWindowLongPtrW(editor, GWL_STYLE) & ES_READONLY) == 0, "Editing toggle did not work.");
        SendMessageW(search.window, WM_COMMAND, onp::FontGeorgia, 0);
        SendMessageW(search.window, WM_COMMAND, onp::SpacingAiry, 0);
        SendMessageW(search.window, WM_COMMAND, onp::ZoomIn, 0);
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
            if (onp::Document::open(file).text == onp::normalizeNewlines(edited))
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
        check(waitFor([&] { return text(editor) == L"First\nSecond\n"; }),
              "Mixed-ending sample did not open.");
        SendMessageW(window, WM_COMMAND, onp::Reading, 0);
        SendMessageW(editor, EM_SETSEL, 0, -1);
        SendMessageW(editor, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"Recovered named 😀\r\n"));
        check(waitFor([&] { return draftCount(drafts) == 1; }), "Mixed endings did not retain a draft.");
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
        SendMessageW(window, WM_COMMAND, onp::Reading, 0);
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
        check(waitFor([&] { return onp::Document::open(promptFile).text == L"After prompt"; }),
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
        HWND historyPrompt = nullptr;
        HWND acknowledgement = nullptr;
        check(waitFor([&] {
                  historyPrompt = dialogFor(test.process.dwProcessId, L"OpenNotepad");
                  acknowledgement = GetDlgItem(historyPrompt, IDOK);
                  if (!acknowledgement)
                      acknowledgement = GetDlgItem(historyPrompt, IDCANCEL);
                  return historyPrompt && acknowledgement;
              }),
              "History confirmation did not open.");
        PostMessageW(historyPrompt, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(acknowledgement), BN_CLICKED),
                     reinterpret_cast<LPARAM>(acknowledgement));
        check(waitFor([&] { return !IsWindow(historyPrompt); }), "History confirmation did not close.");
        SendMessageW(window, WM_CLOSE, 0, 0);
        check(WaitForSingleObject(test.process.hProcess, 5000) == WAIT_OBJECT_0,
              "The history test window did not close.");
        check(onp::Settings::load().recent.empty(), "Closing a window restored explicitly cleared history.");
        std::cout << checks << " UI checks passed.\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "UI check " << checks << " failed: " << error.what() << '\n';
        return 1;
    }
}
