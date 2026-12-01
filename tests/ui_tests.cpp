#include "document.h"

#include <richedit.h>
#include <windows.h>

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
    TestProcess() {
        if (!std::filesystem::create_directory(folder))
            throw std::runtime_error("Could not create UI test folder.");
    }
    ~TestProcess() {
        if (process.hProcess) {
            TerminateProcess(process.hProcess, 0);
            WaitForSingleObject(process.hProcess, 3000);
            CloseHandle(process.hProcess);
            CloseHandle(process.hThread);
        }
        std::error_code error;
        std::filesystem::remove_all(folder, error);
    }
};

struct WindowSearch {
    DWORD pid;
    HWND window = nullptr;
};

BOOL CALLBACK findWindow(HWND window, LPARAM data) {
    auto &search = *reinterpret_cast<WindowSearch *>(data);
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    wchar_t name[64]{};
    GetClassNameW(window, name, 64);
    if (pid == search.pid && wcscmp(name, L"OpenNotepad.MainWindow") == 0) {
        search.window = window;
        return FALSE;
    }
    return TRUE;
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
    RECT client{}, bounds{}, textBounds{}, save{}, reading{}, settings{};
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
    GetWindowRect(GetDlgItem(window, 203), &save);
    GetWindowRect(GetDlgItem(window, 205), &reading);
    GetWindowRect(GetDlgItem(window, 207), &settings);
    MapWindowPoints(nullptr, window, reinterpret_cast<POINT *>(&settings), 2);
    check(save.right <= reading.left && settings.right <= client.right,
          "Toolbar controls overlap or extend outside the window.");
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

        SendMessageW(search.window, WM_COMMAND, 205, 0);
        check((GetWindowLongPtrW(editor, GWL_STYLE) & ES_READONLY) == 0, "Editing toggle did not work.");
        SendMessageW(search.window, WM_COMMAND, 222, 0);
        SendMessageW(search.window, WM_COMMAND, 226, 0);
        SendMessageW(search.window, WM_COMMAND, 217, 0);
        check(text(editor) == original, "Presentation controls changed text.");
        check(SendMessageW(editor, EM_GETMODIFY, 0, 0) == 0, "Presentation controls marked text modified.");
        checkLayout(search.window, editor);
        SendMessageW(search.window, WM_COMMAND, 203, 0);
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
        SendMessageW(search.window, WM_COMMAND, 203, 0);
        const auto saved = onp::Document::open(file);
        check(saved.text == onp::normalizeNewlines(edited), "UI save lost text.");
        check(saved.encoding == onp::Encoding::Utf8Bom, "UI save lost UTF-8 BOM.");
        check(saved.lineEnding == onp::LineEnding::Lf, "UI save changed line endings.");
        check(SendMessageW(editor, EM_GETMODIFY, 0, 0) == 0, "Saving did not clear the modified flag.");

        SendMessageW(search.window, WM_COMMAND, 201, 0);
        check(text(editor).empty(), "New document did not clear the editor.");
        check((GetWindowLongPtrW(editor, GWL_STYLE) & ES_READONLY) == 0, "New documents must be editable.");
        check(SendMessageW(editor, EM_GETMODIFY, 0, 0) == 0, "New document must not begin modified.");
        std::cout << checks << " UI checks passed.\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "UI check " << checks << " failed: " << error.what() << '\n';
        return 1;
    }
}
