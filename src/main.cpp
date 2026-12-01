#include "app.h"

#include <shellapi.h>
#include <shobjidl.h>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    SetCurrentProcessExplicitAppUserModelID(L"OpenNotepad.Desktop");
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int count = 0;
    LPWSTR *arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    const std::filesystem::path initialFile = arguments && count > 1 ? arguments[1] : L"";
    if (arguments) {
        LocalFree(arguments);
    }
    int result = 1;
    try {
        onp::App app(instance);
        result = app.run(show, initialFile);
    } catch (const std::exception &) {
        MessageBoxW(nullptr, L"OpenNotepad could not start. Try reinstalling the application.",
                    L"OpenNotepad", MB_OK | MB_ICONERROR);
    }
    CoUninitialize();
    return result;
}
