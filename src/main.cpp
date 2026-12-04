#include "app.h"

#include <shellapi.h>
#include <shobjidl.h>

int WINAPI wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int show) {
    SetCurrentProcessExplicitAppUserModelID(L"OpenNotepad.Desktop");
    const auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int count = 0;
    LPWSTR *arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    const std::filesystem::path initialFile = arguments && count > 1 ? arguments[1] : L"";
    if (arguments) {
        LocalFree(arguments);
    }
    int result = 1;
    try {
        if (FAILED(initialized))
            throw std::runtime_error("Windows application services could not be initialized.");
        onp::App app(instance);
        result = app.run(show, initialFile);
    } catch (const std::exception &) {
        MessageBoxW(nullptr, L"OpenNotepad could not start. Try reinstalling the application.",
                    L"OpenNotepad", MB_OK | MB_ICONERROR);
    }
    if (SUCCEEDED(initialized))
        CoUninitialize();
    return result;
}
