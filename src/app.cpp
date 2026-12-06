#include "app.h"
#include "commands.h"
#include "resource.h"

#include <windowsx.h>

#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <richedit.h>
#include <shellapi.h>
#include <uxtheme.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <utility>

namespace onp {
namespace {

constexpr wchar_t windowClass[] = L"OpenNotepad.MainWindow";
constexpr int toolbarHeight = 36;
constexpr int toolbarButtonWidth = 36;
constexpr int statusHeight = 22;
constexpr UINT_PTR smoothScrollTimer = 2;
constexpr wchar_t fileFilter[] = L"Text "
                                 L"documents\0*.txt;*.text;*.log;*.md;*.markdown;*.csv;*.tsv;*.ini;*.cfg;*."
                                 L"conf;*.json;*.xml;*.yaml;*.yml\0"
                                 L"All files\0*.*\0";

class DisabledDialogs {
  public:
    explicit DisabledDialogs(std::array<HWND, 3> windows, HWND owner = nullptr) : windows_(windows) {
        for (auto &window : windows_) {
            if (window && window != owner && IsWindowEnabled(window))
                EnableWindow(window, FALSE);
            else
                window = nullptr;
        }
    }
    ~DisabledDialogs() {
        for (const auto window : windows_)
            if (window && IsWindow(window))
                EnableWindow(window, TRUE);
    }
    DisabledDialogs(const DisabledDialogs &) = delete;
    DisabledDialogs &operator=(const DisabledDialogs &) = delete;

  private:
    std::array<HWND, 3> windows_;
};

std::wstring controlText(HWND window) {
    const int length = GetWindowTextLengthW(window);
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(window, text.data(), length + 1);
    text.resize(static_cast<size_t>(length));
    return text;
}

void menuItem(HMENU menu, UINT id, const wchar_t *text, bool checked = false, bool enabled = true) {
    AppendMenuW(menu, MF_STRING | (checked ? MF_CHECKED : 0) | (enabled ? 0 : MF_GRAYED), id, text);
}

void submenu(HMENU parent, HMENU child, const wchar_t *name) {
    AppendMenuW(parent, MF_POPUP, reinterpret_cast<UINT_PTR>(child), name);
}

HFONT font(int size, int dpi) {
    return CreateFontW(-MulDiv(size, dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

HFONT iconFont(int size, int dpi) {
    const auto dc = GetDC(nullptr);
    if (!dc)
        return nullptr;
    constexpr wchar_t glyphs[] = L"\xE7C3\xE8E5\xE736\xE718\xE74E\xE7A7\xE7A6\xE713\xE921\xE922\xE923\xE8BB";
    for (const auto face : {L"Segoe Fluent Icons", L"Segoe MDL2 Assets"}) {
        const auto candidate = CreateFontW(-MulDiv(size, dpi, 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                           ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
        if (!candidate)
            continue;
        const auto previous = SelectObject(dc, candidate);
        wchar_t actual[LF_FACESIZE]{};
        std::array<WORD, std::size(glyphs) - 1> indices{};
        const bool usable =
            GetTextFaceW(dc, LF_FACESIZE, actual) && _wcsicmp(actual, face) == 0 &&
            GetGlyphIndicesW(dc, glyphs, static_cast<int>(indices.size()), indices.data(),
                             GGI_MARK_NONEXISTING_GLYPHS) != GDI_ERROR &&
            std::none_of(indices.begin(), indices.end(), [](WORD index) { return index == 0xFFFF; });
        SelectObject(dc, previous);
        if (usable) {
            ReleaseDC(nullptr, dc);
            return candidate;
        }
        DeleteObject(candidate);
    }
    ReleaseDC(nullptr, dc);
    return nullptr;
}

// One optical weight and grid for all app actions. Supersampling keeps rounded strokes
// smooth at 100% DPI without loading icon packs, fonts, or a graphics runtime.
bool toolbarIcon(HDC dc, int id, const RECT &rect, COLORREF ink, int dpi) {
    if (id != File && id != Open && id != Reading && id != Pin && id != Save && id != Undo && id != Redo &&
        id != Preferences)
        return false;
    const int size = MulDiv(24, dpi, 96);
    const int resolution = size * 4;
    const auto memory = CreateCompatibleDC(dc);
    const auto bitmap = CreateCompatibleBitmap(dc, resolution, resolution);
    const int x = (rect.left + rect.right - size) / 2;
    const int y = (rect.top + rect.bottom - size) / 2;
    const auto background = CreateSolidBrush(GetPixel(dc, x + size / 2, y + size / 2));
    LOGBRUSH brush{BS_SOLID, ink, 0};
    const auto pen = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND,
                                  std::max(1, MulDiv(7, dpi, 96)), &brush, 0, nullptr);
    if (!memory || !bitmap || !background || !pen) {
        if (pen)
            DeleteObject(pen);
        if (background)
            DeleteObject(background);
        if (bitmap)
            DeleteObject(bitmap);
        if (memory)
            DeleteDC(memory);
        return false;
    }
    const auto oldBitmap = SelectObject(memory, bitmap);
    RECT canvas{0, 0, resolution, resolution};
    FillRect(memory, &canvas, background);
    const auto oldPen = SelectObject(memory, pen);
    const auto oldBrush = SelectObject(memory, GetStockObject(HOLLOW_BRUSH));
    const auto unit = [&](int value) { return MulDiv(value, resolution, 24); };
    const auto line = [&](int x1, int y1, int x2, int y2) {
        MoveToEx(memory, unit(x1), unit(y1), nullptr);
        LineTo(memory, unit(x2), unit(y2));
    };
    const auto path = [&](std::initializer_list<POINT> points) {
        bool first = true;
        for (const auto point : points) {
            if (first)
                MoveToEx(memory, unit(point.x), unit(point.y), nullptr);
            else
                LineTo(memory, unit(point.x), unit(point.y));
            first = false;
        }
    };
    switch (id) {
    case File:
        path({{13, 3}, {5, 3}, {5, 21}, {19, 21}, {19, 9}, {13, 3}, {13, 9}, {19, 9}});
        line(8, 13, 15, 13);
        line(8, 17, 13, 17);
        break;
    case Open:
        path({{3, 9}, {3, 5}, {9, 5}, {12, 8}, {21, 8}, {21, 20}, {3, 20}, {3, 9}, {21, 9}});
        break;
    case Reading:
        path({{12, 6},
              {9, 4},
              {3, 4},
              {3, 19},
              {9, 19},
              {12, 21},
              {15, 19},
              {21, 19},
              {21, 4},
              {15, 4},
              {12, 6},
              {12, 21}});
        break;
    case Pin:
        path({{8, 3}, {16, 3}, {15, 6}, {15, 11}, {18, 14}, {6, 14}, {9, 11}, {9, 6}, {8, 3}});
        line(12, 14, 12, 21);
        break;
    case Save:
        path({{4, 3}, {17, 3}, {21, 7}, {21, 21}, {3, 21}, {3, 3}, {4, 3}});
        path({{7, 3}, {7, 9}, {16, 9}, {16, 3}});
        path({{7, 21}, {7, 14}, {17, 14}, {17, 21}});
        break;
    case Undo:
    case Redo: {
        const auto mirror = [&](int value) { return id == Undo ? value : 24 - value; };
        const POINT curve[]{{unit(mirror(4)), unit(8)},
                            {unit(mirror(20)), unit(5)},
                            {unit(mirror(24)), unit(19)},
                            {unit(mirror(12)), unit(20)}};
        PolyBezier(memory, curve, 4);
        path({{mirror(9), 3}, {mirror(4), 8}, {mirror(9), 13}});
        break;
    }
    case Preferences:
        // Three sliders stay legible at small sizes, unlike a crowded tiny gear.
        line(4, 6, 8, 6);
        line(14, 6, 20, 6);
        line(4, 12, 13, 12);
        line(19, 12, 20, 12);
        line(4, 18, 5, 18);
        line(11, 18, 20, 18);
        for (const POINT center : {POINT{11, 6}, POINT{16, 12}, POINT{8, 18}})
            Ellipse(memory, unit(center.x - 3), unit(center.y - 3), unit(center.x + 3), unit(center.y + 3));
        break;
    }
    const auto saved = SaveDC(dc);
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, nullptr);
    const bool drawn =
        StretchBlt(dc, x, y, size, size, memory, 0, 0, resolution, resolution, SRCCOPY) != FALSE;
    RestoreDC(dc, saved);
    SelectObject(memory, oldBrush);
    SelectObject(memory, oldPen);
    SelectObject(memory, oldBitmap);
    DeleteObject(pen);
    DeleteObject(background);
    DeleteObject(bitmap);
    DeleteDC(memory);
    return drawn;
}

struct FlagScope {
    bool &flag;
    bool previous;
    explicit FlagScope(bool &value) : flag(value), previous(std::exchange(value, true)) {}
    ~FlagScope() {
        flag = previous;
    }
};

struct MessageData {
    App *app;
    HWND owner;
    const wchar_t *text;
    const wchar_t *title;
    UINT type;
    const wchar_t *yes;
    const wchar_t *no;
};

std::wstring plainEditorText(HWND editor) {
    GETTEXTLENGTHEX length{GTL_PRECISE | GTL_NUMCHARS, 1200};
    const auto count = SendMessageW(editor, EM_GETTEXTLENGTHEX, reinterpret_cast<WPARAM>(&length), 0);
    if (count < 0)
        throw std::runtime_error("The text could not be read from the editor.");
    std::wstring text(static_cast<size_t>(count) + 1, L'\0');
    GETTEXTEX options{};
    options.cb = static_cast<DWORD>(text.size() * sizeof(wchar_t));
    options.codepage = 1200;
    const auto copied = SendMessageW(editor, EM_GETTEXTEX, reinterpret_cast<WPARAM>(&options),
                                     reinterpret_cast<LPARAM>(text.data()));
    if (copied < 0 || copied > count)
        throw std::runtime_error("The document text could not be read completely.");
    text.resize(static_cast<size_t>(copied));
    return normalizeNewlines(text);
}

int dialogPixels(HWND window, int value, int fallbackDpi) {
    using DpiFunction = UINT(WINAPI *)(HWND);
    static const auto getDpi =
        reinterpret_cast<DpiFunction>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    return MulDiv(value, getDpi ? static_cast<int>(getDpi(window)) : fallbackDpi, 96);
}

} // namespace

App::App(HINSTANCE instance) : instance_(instance), settings_(Settings::load()) {}

App::~App() {
    if (accelerators_)
        DestroyAcceleratorTable(accelerators_);
    if (uiFont_)
        DeleteObject(uiFont_);
    if (titleFont_)
        DeleteObject(titleFont_);
    if (iconFont_)
        DeleteObject(iconFont_);
    if (windowIconFont_)
        DeleteObject(windowIconFont_);
    if (backgroundBrush_)
        DeleteObject(backgroundBrush_);
    if (surfaceBrush_)
        DeleteObject(surfaceBrush_);
    if (panelBrush_)
        DeleteObject(panelBrush_);
    if (richEdit_)
        FreeLibrary(richEdit_);
}

int App::px(int value) const {
    return MulDiv(value, dpi_, 96);
}

int App::run(int show, const std::filesystem::path &initialFile) {
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES};
    InitCommonControlsEx(&controls);
    richEdit_ = LoadLibraryExW(L"Msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!richEdit_) {
        throw std::runtime_error("The Windows text control is unavailable.");
    }
    WNDCLASSEXW type{};
    type.cbSize = sizeof(type);
    type.hInstance = instance_;
    type.lpfnWndProc = windowProc;
    type.lpszClassName = windowClass;
    type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    type.hIcon = LoadIconW(instance_, MAKEINTRESOURCEW(IDI_APP));
    type.hIconSm = type.hIcon;
    if (!RegisterClassExW(&type)) {
        throw std::runtime_error("The application window could not be registered.");
    }
    const HDC screen = GetDC(nullptr);
    dpi_ = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(nullptr, screen);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    window_ =
        CreateWindowExW(0, windowClass, L"OpenNotepad", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT,
                        CW_USEDEFAULT, std::min<LONG>(px(settings_.windowWidth), work.right - work.left),
                        std::min<LONG>(px(settings_.windowHeight), work.bottom - work.top), nullptr, nullptr,
                        instance_, this);
    if (!window_) {
        throw std::runtime_error("The application window could not be created.");
    }
    std::array<ACCEL, 15> shortcuts{{{FCONTROL | FVIRTKEY, 'N', New},
                                     {FCONTROL | FVIRTKEY, 'O', Open},
                                     {FCONTROL | FVIRTKEY, 'S', Save},
                                     {FCONTROL | FSHIFT | FVIRTKEY, 'S', SaveAs},
                                     {FCONTROL | FVIRTKEY, 'F', Find},
                                     {FCONTROL | FVIRTKEY, 'H', Find},
                                     {FVIRTKEY, VK_F3, FindNext},
                                     {FCONTROL | FVIRTKEY, 'R', Reading},
                                     {FCONTROL | FSHIFT | FVIRTKEY, 'T', Pin},
                                     {FCONTROL | FVIRTKEY, VK_OEM_PLUS, ZoomIn},
                                     {FCONTROL | FVIRTKEY, VK_ADD, ZoomIn},
                                     {FCONTROL | FVIRTKEY, VK_OEM_MINUS, ZoomOut},
                                     {FCONTROL | FVIRTKEY, VK_SUBTRACT, ZoomOut},
                                     {FCONTROL | FVIRTKEY, '0', ZoomReset},
                                     {FVIRTKEY, VK_F10, File}}};
    accelerators_ = CreateAcceleratorTableW(shortcuts.data(), static_cast<int>(shortcuts.size()));
    ShowWindow(window_, show);
    UpdateWindow(window_);
    if (!initialFile.empty()) {
        open(initialFile);
    } else {
        openDraft();
    }
    if (show != SW_HIDE && !settings_.defaultPromptShown) {
        settings_.defaultPromptShown = true;
        persistSettings();
    }
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (defaultsWindow_ && IsDialogMessageW(defaultsWindow_, &message))
            continue;
        if (settingsWindow_ && IsDialogMessageW(settingsWindow_, &message))
            continue;
        if (findDialog_ && (message.hwnd == findDialog_ || IsChild(findDialog_, message.hwnd))) {
            // App shortcuts must work from the modeless search fields as well.
            // Native field shortcuts (copy, paste, undo) are not app accelerators.
            if (TranslateAcceleratorW(window_, accelerators_, &message))
                continue;
            if (IsDialogMessageW(findDialog_, &message))
                continue;
        }
        if (TranslateAcceleratorW(window_, accelerators_, &message))
            continue;
        if (IsDialogMessageW(window_, &message))
            continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}

LRESULT CALLBACK App::windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    auto app = reinterpret_cast<App *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto create = reinterpret_cast<CREATESTRUCTW *>(lParam);
        app = static_cast<App *>(create->lpCreateParams);
        app->window_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    if (app) {
        try {
            return app->handle(message, wParam, lParam);
        } catch (const std::exception &error) {
            app->showError(error);
            return 0;
        }
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

LRESULT App::handle(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE:
        updateColors();
        createControls();
        applyAppearance();
        updateTitle();
        SetWindowPos(window_, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        DragAcceptFiles(window_, TRUE);
        SetTimer(window_, 1, 500, nullptr);
        return 0;
    case WM_SIZE:
        layout();
        SetWindowTextW(GetDlgItem(window_, Maximize), IsZoomed(window_) ? L"Restore" : L"Maximize");
        InvalidateRect(GetDlgItem(window_, Maximize), nullptr, TRUE);
        InvalidateRect(window_, nullptr, FALSE);
        return 0;
    case WM_GETMINMAXINFO: {
        const auto info = reinterpret_cast<MINMAXINFO *>(lParam);
        info->ptMinTrackSize = {px(480), px(320)};
        return 0;
    }
    case WM_NCCALCSIZE: {
        auto rect = reinterpret_cast<RECT *>(lParam);
        const LONG top = rect->top;
        DefWindowProcW(window_, message, wParam, lParam);
        rect->top = top;
        if (IsZoomed(window_)) {
            MONITORINFO monitor{sizeof(monitor)};
            if (GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &monitor))
                rect->top = monitor.rcWork.top;
        }
        return 0;
    }
    case WM_NCHITTEST: {
        POINT point{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
        POINT local = point;
        ScreenToClient(window_, &local);
        RECT client{};
        GetClientRect(window_, &client);
        const int border = px(5);
        if (!IsZoomed(window_)) {
            const bool left = local.x < border;
            const bool right = local.x >= client.right - border;
            const bool top = local.y < border;
            const bool bottom = local.y >= client.bottom - border;
            if (top)
                return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
            if (bottom)
                return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
            if (left)
                return HTLEFT;
            if (right)
                return HTRIGHT;
        }
        if (local.y < px(toolbarHeight)) {
            const HWND child = ChildWindowFromPointEx(window_, local, CWP_SKIPINVISIBLE);
            return child && child != window_ ? HTCLIENT : HTCAPTION;
        }
        break;
    }
    case WM_NCLBUTTONDBLCLK:
        if (wParam == HTCAPTION) {
            SendMessageW(window_, WM_SYSCOMMAND, IsZoomed(window_) ? SC_RESTORE : SC_MAXIMIZE, 0);
            return 0;
        }
        break;
    case WM_NCRBUTTONUP:
        if (wParam == HTCAPTION) {
            systemMenu(POINT{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))});
            return 0;
        }
        break;
    case WM_NCACTIVATE:
        InvalidateRect(window_, nullptr, FALSE);
        return TRUE;
    case WM_DPICHANGED: {
        dpi_ = HIWORD(wParam);
        const auto rect = reinterpret_cast<RECT *>(lParam);
        SetWindowPos(window_, nullptr, rect->left, rect->top, rect->right - rect->left,
                     rect->bottom - rect->top, SWP_NOZORDER | SWP_NOACTIVATE);
        applyAppearance();
        return 0;
    }
    case WM_SETTINGCHANGE:
    case WM_SYSCOLORCHANGE:
        updateColors();
        applyAppearance();
        return 0;
    case WM_FONTCHANGE:
        if (settingsWindow_)
            populateFonts(settingsWindow_);
        applyAppearance();
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE)
            stopSmoothScroll();
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        paint();
        return 0;
    case WM_DRAWITEM:
        drawButton(*reinterpret_cast<DRAWITEMSTRUCT *>(lParam));
        return TRUE;
    case WM_COMMAND:
        if (reinterpret_cast<HWND>(lParam) == editor_) {
            if (HIWORD(wParam) == EN_CHANGE && !loading_) {
                stopSmoothScroll();
                SendMessageW(editor_, EM_SETMODIFY, TRUE, 0);
                statsDirty_ = true;
                deadline_ = GetTickCount64() + 900;
                autoSaveError_ = false;
                saveState_.clear();
                updateTitle();
            }
        } else {
            command(LOWORD(wParam));
        }
        return 0;
    case WM_NOTIFY:
        if (reinterpret_cast<NMHDR *>(lParam)->code == TTN_GETDISPINFOW) {
            auto info = reinterpret_cast<NMTTDISPINFOW *>(lParam);
            tooltipText_ = controlText(reinterpret_cast<HWND>(info->hdr.idFrom));
            if (static_cast<int>(GetDlgCtrlID(reinterpret_cast<HWND>(info->hdr.idFrom))) == AutoSaveSetting &&
                !saveState_.empty())
                tooltipText_ += L": " + saveState_;
            info->lpszText = tooltipText_.data();
            return 0;
        }
        if (reinterpret_cast<NMHDR *>(lParam)->hwndFrom == editor_)
            updateStatus();
        return 0;
    case WM_TIMER:
        if (wParam == smoothScrollTimer) {
            animateScroll();
            return 0;
        }
        if (deadline_ && GetTickCount64() >= deadline_ && !manualSaving_ && !loading_) {
            deadline_ = 0;
            if (settings_.autoSave && !autoSaving_ &&
                (SendMessageW(editor_, EM_GETMODIFY, 0, 0) || formatDirty_))
                autoSave();
        }
        updateStatus();
        return 0;
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, window_, 0};
        TrackMouseEvent(&tracking);
        const auto control = ChildWindowFromPointEx(
            window_, POINT{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}, CWP_SKIPINVISIBLE);
        const int id = control ? static_cast<int>(GetDlgCtrlID(control)) : 0;
        if (id && id != hovered_) {
            const int previous = hovered_;
            hovered_ = id;
            if (previous)
                InvalidateRect(GetDlgItem(window_, previous), nullptr, TRUE);
            InvalidateRect(GetDlgItem(window_, id), nullptr, TRUE);
        } else if (!id && hovered_) {
            InvalidateRect(GetDlgItem(window_, hovered_), nullptr, TRUE);
            hovered_ = 0;
        }
        break;
    }
    case WM_MOUSELEAVE:
        if (hovered_) {
            InvalidateRect(GetDlgItem(window_, hovered_), nullptr, TRUE);
            hovered_ = 0;
        }
        break;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORDLG: {
        const auto dc = reinterpret_cast<HDC>(wParam);
        SetTextColor(dc, foreground_);
        SetBkColor(dc, surface_);
        return reinterpret_cast<LRESULT>(surfaceBrush_);
    }
    case WM_DROPFILES: {
        const auto drop = reinterpret_cast<HDROP>(wParam);
        const UINT length = DragQueryFileW(drop, 0, nullptr, 0);
        std::wstring path(static_cast<size_t>(length) + 1, L'\0');
        DragQueryFileW(drop, 0, path.data(), length + 1);
        path.resize(length);
        DragFinish(drop);
        if (confirmDiscard())
            open(path);
        return 0;
    }
    case WM_SETFOCUS:
        if (editor_)
            SetFocus(editor_);
        return 0;
    case WM_QUERYENDSESSION:
        discardOnShutdown_ = false;
        if (SendMessageW(editor_, EM_GETMODIFY, 0, 0) || formatDirty_) {
            if (settings_.autoSave && autoSave())
                return TRUE;
        }
        return confirmDiscard(&discardOnShutdown_) ? TRUE : FALSE;
    case WM_ENDSESSION:
        if (wParam && discardOnShutdown_)
            discardDraft();
        discardOnShutdown_ = false;
        return 0;
    case WM_CLOSE: {
        stopSmoothScroll();
        bool discard = false;
        if (SendMessageW(editor_, EM_GETMODIFY, 0, 0) || formatDirty_) {
            if (settings_.autoSave) {
                if (!autoSave() && !confirmDiscard(&discard))
                    return 0;
            } else if (!confirmDiscard(&discard)) {
                return 0;
            }
        }
        rememberPosition();
        if (!IsZoomed(window_) && !IsIconic(window_)) {
            RECT rect{};
            GetWindowRect(window_, &rect);
            settings_.windowWidth = MulDiv(rect.right - rect.left, 96, dpi_);
            settings_.windowHeight = MulDiv(rect.bottom - rect.top, 96, dpi_);
        }
        if (!persistSettings()) {
            FlagScope deciding(manualSaving_);
            if (showMessage(window_,
                            L"Your preferences could not be saved. Close anyway?\n\n"
                            L"Your documents and recovery drafts are unaffected.",
                            L"Preferences not saved", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
                return 0;
        }
        if (discard)
            discardDraft();
        if (defaultsWindow_)
            DestroyWindow(defaultsWindow_);
        if (findDialog_)
            DestroyWindow(findDialog_);
        if (settingsWindow_)
            DestroyWindow(settingsWindow_);
        DestroyWindow(window_);
        return 0;
    }
    case WM_DESTROY:
        stopSmoothScroll();
        KillTimer(window_, 1);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window_, message, wParam, lParam);
}

void App::createControls() {
    const std::array<std::pair<int, const wchar_t *>, 12> items{{{File, L"File (F10)"},
                                                                 {Open, L"Open (Ctrl+O)"},
                                                                 {Reading, L"Reading mode (Ctrl+R)"},
                                                                 {Pin, L"Always on top (Ctrl+Shift+T)"},
                                                                 {Save, L"Save (Ctrl+S)"},
                                                                 {Undo, L"Undo (Ctrl+Z)"},
                                                                 {Redo, L"Redo (Ctrl+Y)"},
                                                                 {Preferences, L"Settings"},
                                                                 {Minimize, L"Minimize"},
                                                                 {Maximize, L"Maximize"},
                                                                 {CloseWindow, L"Close"},
                                                                 {AutoSaveSetting, L"Auto Save"}}};
    for (const auto &item : items) {
        const HWND button = CreateWindowExW(
            0, L"BUTTON", item.second, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, window_,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(item.first)), instance_, nullptr);
        buttons_.push_back(button);
        SetWindowSubclass(button, buttonProc, 1, reinterpret_cast<DWORD_PTR>(this));
    }
    tooltip_ =
        CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0,
                        0, 0, 0, window_, nullptr, instance_, nullptr);
    TOOLINFOW tip{sizeof(tip), TTF_SUBCLASS | TTF_IDISHWND};
    tip.hwnd = window_;
    tip.lpszText = LPSTR_TEXTCALLBACKW;
    for (const auto button : buttons_) {
        tip.uId = reinterpret_cast<UINT_PTR>(button);
        SendMessageW(tooltip_, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tip));
    }
    editor_ = CreateWindowExW(0, MSFTEDIT_CLASS, L"",
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE |
                                  ES_NOHIDESEL | ES_WANTRETURN,
                              0, 0, 0, 0, window_, reinterpret_cast<HMENU>(100), instance_, nullptr);
    if (!editor_)
        throw std::runtime_error("The text editor could not be created.");
    SendMessageW(editor_, EM_SETTEXTMODE, TM_PLAINTEXT, 0);
    SendMessageW(editor_, EM_EXLIMITTEXT, 0, static_cast<LPARAM>(maxFileBytes));
    SendMessageW(editor_, EM_SETEVENTMASK, 0, ENM_CHANGE | ENM_SELCHANGE | ENM_SCROLL);
    SendMessageW(editor_, EM_SETUNDOLIMIT, 500, 0);
    SendMessageW(editor_, EM_SETOPTIONS, ECOOP_OR, ECO_AUTOVSCROLL | ECO_AUTOHSCROLL | ECO_NOHIDESEL);
    SetWindowSubclass(editor_, editProc, 1, reinterpret_cast<DWORD_PTR>(this));
}

void App::updateColors() {
    BOOL animations = TRUE;
    systemAnimations_ = SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0) && animations;
    HIGHCONTRASTW contrast{sizeof(contrast), 0, nullptr};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
    highContrast_ = (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
    background_ = highContrast_ ? GetSysColor(COLOR_WINDOW) : RGB(32, 32, 32);
    surface_ = background_;
    foreground_ = highContrast_ ? GetSysColor(COLOR_WINDOWTEXT) : RGB(235, 235, 235);
    muted_ = highContrast_ ? GetSysColor(COLOR_WINDOWTEXT) : RGB(157, 166, 181);
    accent_ = highContrast_ ? GetSysColor(COLOR_HIGHLIGHTTEXT) : RGB(95, 190, 235);
    if (backgroundBrush_)
        DeleteObject(backgroundBrush_);
    if (surfaceBrush_)
        DeleteObject(surfaceBrush_);
    if (panelBrush_)
        DeleteObject(panelBrush_);
    backgroundBrush_ = CreateSolidBrush(background_);
    surfaceBrush_ = CreateSolidBrush(surface_);
    panelBrush_ = CreateSolidBrush(highContrast_ ? surface_ : RGB(43, 43, 43));
    const BOOL dark = highContrast_ ? FALSE : TRUE;
    DwmSetWindowAttribute(window_, 20, &dark, sizeof(dark));
}

void App::applyAppearance() {
    FlagScope presentation(loading_);
    if (uiFont_)
        DeleteObject(uiFont_);
    uiFont_ = font(10, dpi_);
    if (titleFont_)
        DeleteObject(titleFont_);
    if (iconFont_)
        DeleteObject(iconFont_);
    if (windowIconFont_)
        DeleteObject(windowIconFont_);
    titleFont_ = font(11, dpi_);
    iconFont_ = iconFont(18, dpi_);
    windowIconFont_ = iconFont(10, dpi_);
    for (const auto button : buttons_) {
        SendMessageW(button, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
    }
    if (editor_) {
        const bool dirty = SendMessageW(editor_, EM_GETMODIFY, 0, 0) != 0;
        CHARRANGE selection{};
        SendMessageW(editor_, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&selection));
        SendMessageW(editor_, WM_SETREDRAW, FALSE, 0);
        SendMessageW(editor_, EM_SETBKGNDCOLOR, 0, surface_);
        CHARFORMAT2W text{};
        text.cbSize = sizeof(text);
        text.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_CHARSET;
        text.yHeight = settings_.fontSize * 20;
        text.crTextColor = foreground_;
        text.bCharSet = DEFAULT_CHARSET;
        wcsncpy_s(text.szFaceName, settings_.font.c_str(), _TRUNCATE);
        SendMessageW(editor_, EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&text));
        SendMessageW(editor_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&selection));
        SendMessageW(editor_, EM_SETMODIFY, dirty, 0);
        SendMessageW(editor_, EM_SETTARGETDEVICE, 0, settings_.wrap ? 0 : 1);
        // Older RichEdit versions retain the horizontal bar after reflow unless explicitly told.
        SendMessageW(editor_, EM_SHOWSCROLLBAR, SB_HORZ, settings_.wrap ? FALSE : TRUE);
        SetWindowTheme(editor_, highContrast_ ? nullptr : L"DarkMode_Explorer", nullptr);
        SendMessageW(editor_, WM_SETREDRAW, TRUE, 0);
        layout();
        InvalidateRect(editor_, nullptr, TRUE);
    }
    InvalidateRect(window_, nullptr, TRUE);
    if (findDialog_)
        themeDialog(findDialog_);
    if (settingsWindow_)
        themeDialog(settingsWindow_);
    if (defaultsWindow_)
        themeDialog(defaultsWindow_);
}

void App::layout() {
    stopSmoothScroll();
    if (!editor_)
        return;
    FlagScope presentation(loading_);
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right;
    const int height = client.bottom;
    const auto place = [&](int id, int x, int w) {
        MoveWindow(GetDlgItem(window_, id), x, 0, px(w), px(toolbarHeight), TRUE);
    };
    int action = 0;
    for (const int id : {File, Open, Reading, Pin, Save, Undo, Redo})
        place(id, px(action++ * toolbarButtonWidth), toolbarButtonWidth);
    place(Preferences, width - px(174), 36);
    place(Minimize, width - px(138), 46);
    place(Maximize, width - px(92), 46);
    place(CloseWindow, width - px(46), 46);
    MoveWindow(editor_, 0, px(toolbarHeight), width, std::max(0, height - px(toolbarHeight + statusHeight)),
               TRUE);
    RECT textRect{};
    GetClientRect(editor_, &textRect);
    InflateRect(&textRect, -px(4), -px(4));
    SendMessageW(editor_, EM_SETRECTNP, 0, reinterpret_cast<LPARAM>(&textRect));
    const bool dirty = SendMessageW(editor_, EM_GETMODIFY, 0, 0) != 0;
    CHARRANGE selection{};
    SendMessageW(editor_, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&selection));
    CHARRANGE all{0, -1};
    SendMessageW(editor_, WM_SETREDRAW, FALSE, 0);
    SendMessageW(editor_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&all));
    PARAFORMAT2 paragraph{};
    paragraph.cbSize = sizeof(paragraph);
    paragraph.dwMask = PFM_LINESPACING;
    paragraph.bLineSpacingRule = 5;
    paragraph.dyLineSpacing = settings_.lineHeight / 5;
    SendMessageW(editor_, EM_SETPARAFORMAT, 0, reinterpret_cast<LPARAM>(&paragraph));
    SendMessageW(editor_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&selection));
    SendMessageW(editor_, EM_SETMODIFY, dirty, 0);
    SendMessageW(editor_, WM_SETREDRAW, TRUE, 0);
    if (settings_.wrap)
        ShowScrollBar(editor_, SB_HORZ, FALSE);
    InvalidateRect(editor_, nullptr, TRUE);
    layoutStatus();
}

void App::paint() {
    PAINTSTRUCT paint{};
    const HDC dc = BeginPaint(window_, &paint);
    const int saved = SaveDC(dc);
    RECT client{};
    GetClientRect(window_, &client);
    FillRect(dc, &client, backgroundBrush_);
    SetBkMode(dc, TRANSPARENT);
    RECT divider{0, px(toolbarHeight) - 1, client.right, px(toolbarHeight)};
    const HBRUSH dividerBrush = CreateSolidBrush(highContrast_ ? foreground_ : RGB(59, 59, 59));
    FillRect(dc, &divider, dividerBrush);
    divider = {0, client.bottom - px(statusHeight), client.right, client.bottom - px(statusHeight) + 1};
    FillRect(dc, &divider, dividerBrush);
    SelectObject(dc, titleFont_ ? titleFont_ : uiFont_);
    RECT title{px(7 * toolbarButtonWidth + 8), 0, client.right - px(182), px(toolbarHeight)};
    const int half = std::min(client.right / 2 - title.left, title.right - client.right / 2);
    if (half >= px(40)) {
        title.left = client.right / 2 - half;
        title.right = client.right / 2 + half;
    }
    SetTextColor(dc, foreground_);
    const auto titleText = controlText(window_);
    DrawTextW(dc, titleText.c_str(), -1, &title,
              DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(dc, uiFont_);
    SetTextColor(dc, muted_);
    for (const auto &part : statusParts_) {
        RECT line{part.first.left, part.first.top + 1, part.first.left + 1, part.first.bottom};
        FillRect(dc, &line, dividerBrush);
        RECT text = part.first;
        InflateRect(&text, -px(8), 0);
        DrawTextW(dc, part.second.c_str(), -1, &text,
                  DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    DeleteObject(dividerBrush);
    RestoreDC(dc, saved);
    EndPaint(window_, &paint);
}

void App::layoutStatus() {
    if (!editor_)
        return;
    RECT client{};
    GetClientRect(window_, &client);
    CHARRANGE selection{};
    SendMessageW(editor_, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&selection));
    const auto row = SendMessageW(editor_, EM_EXLINEFROMCHAR, 0, selection.cpMin);
    const auto start = SendMessageW(editor_, EM_LINEINDEX, static_cast<WPARAM>(row), 0);
    SCROLLINFO scroll{sizeof(scroll), SIF_ALL, 0, 0, 0, 0, 0};
    GetScrollInfo(editor_, SB_VERT, &scroll);
    const auto range = static_cast<long long>(scroll.nMax) - scroll.nPage + 1;
    const auto percent =
        range > 0 ? std::clamp(static_cast<long long>(scroll.nPos) * 1000 / range, 0LL, 1000LL) : 0;
    std::wstring autosave = settingsError_        ? L"Settings not saved"
                            : !settings_.autoSave ? L"Auto Save off"
                            : autoSaveError_      ? L"Save paused"
                                                  : L"Auto Save";
    if (!settingsError_ && !autoSaveError_ && GetTickCount64() < noticeUntil_)
        autosave = notice_;
    std::vector<std::wstring> fields{
        autosave,
        L"Ln " + std::to_wstring(row + 1) + L", Col " + std::to_wstring(selection.cpMin - start + 1),
        std::to_wstring(percent / 10) + L"." + std::to_wstring(percent % 10) + L"%",
        std::to_wstring(characters_) + L" characters",
        document_.mixedEndings                     ? L"Mixed endings"
        : document_.lineEnding == LineEnding::CrLf ? L"Win (CRLF)"
        : document_.lineEnding == LineEnding::Lf   ? L"Unix (LF)"
                                                   : L"Mac (CR)",
        std::wstring(L"Encoding: ") + encodingName(document_.encoding)};
    HDC dc = GetDC(window_);
    const auto previous = SelectObject(dc, uiFont_);
    std::vector<int> widths;
    int total = 0;
    for (const auto &field : fields) {
        SIZE size{};
        GetTextExtentPoint32W(dc, field.c_str(), static_cast<int>(field.size()), &size);
        widths.push_back(size.cx + px(20));
        total += widths.back();
    }
    SelectObject(dc, previous);
    ReleaseDC(window_, dc);
    for (const size_t optional : {size_t{2}, size_t{4}, size_t{3}, size_t{1}}) {
        if (total <= client.right)
            break;
        total -= widths[optional];
        widths[optional] = 0;
    }
    statusParts_.clear();
    int x = std::max(0, static_cast<int>(client.right) - total);
    SetWindowTextW(GetDlgItem(window_, AutoSaveSetting), autosave.c_str());
    MoveWindow(GetDlgItem(window_, AutoSaveSetting), x, client.bottom - px(statusHeight), widths[0],
               px(statusHeight), TRUE);
    x += widths[0];
    for (size_t i = 1; i < fields.size(); ++i) {
        if (!widths[i])
            continue;
        statusParts_.push_back(
            {RECT{x, client.bottom - px(statusHeight), x + widths[i], client.bottom}, fields[i]});
        x += widths[i];
    }
}

void App::drawButton(const DRAWITEMSTRUCT &item) {
    const int saved = SaveDC(item.hDC);
    FillRect(item.hDC, &item.rcItem, backgroundBrush_);
    const bool active = (item.CtlID == Reading && reading_) || (item.CtlID == Pin && pinned_);
    const bool pressed = (item.itemState & ODS_SELECTED) != 0;
    const bool hover = hovered_ == static_cast<int>(item.CtlID);
    if (pressed || hover || (highContrast_ && active)) {
        const COLORREF fill = highContrast_                        ? GetSysColor(COLOR_HIGHLIGHT)
                              : item.CtlID == CloseWindow && hover ? RGB(196, 43, 28)
                              : pressed                            ? RGB(56, 56, 56)
                                                                   : RGB(48, 48, 48);
        const HBRUSH brush = CreateSolidBrush(fill);
        if (!highContrast_ && item.CtlID != AutoSaveSetting && item.CtlID < Minimize) {
            RECT hoverRect = item.rcItem;
            InflateRect(&hoverRect, -px(3), -px(3));
            SelectObject(item.hDC, GetStockObject(NULL_PEN));
            const auto previous = SelectObject(item.hDC, brush);
            RoundRect(item.hDC, hoverRect.left, hoverRect.top, hoverRect.right, hoverRect.bottom, px(6),
                      px(6));
            SelectObject(item.hDC, previous);
        } else {
            FillRect(item.hDC, &item.rcItem, brush);
        }
        DeleteObject(brush);
    }
    RECT rule = item.rcItem;
    if (item.CtlID == AutoSaveSetting)
        rule.bottom = rule.top + 1;
    else
        rule.top = rule.bottom - 1;
    const auto divider = CreateSolidBrush(highContrast_ ? foreground_ : RGB(59, 59, 59));
    FillRect(item.hDC, &rule, divider);
    if (item.CtlID == AutoSaveSetting) {
        rule = item.rcItem;
        rule.right = rule.left + 1;
        FillRect(item.hDC, &rule, divider);
    }
    DeleteObject(divider);
    SetBkMode(item.hDC, TRANSPARENT);
    const COLORREF ink =
        highContrast_ ? GetSysColor(active || pressed || hover ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT)
        : item.CtlID == CloseWindow && hover ? RGB(255, 255, 255)
        : active                             ? accent_
                                             : foreground_;
    SelectObject(item.hDC, uiFont_);
    RECT rect = item.rcItem;
    if (item.CtlID == AutoSaveSetting) {
        SetTextColor(item.hDC, autoSaveError_ && !highContrast_ ? RGB(235, 184, 100) : muted_);
        auto label = controlText(item.hwndItem);
        DrawTextW(item.hDC, label.c_str(), -1, &rect, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
    } else {
        drawIcon(item.hDC, item.CtlID, rect,
                 IsWindowEnabled(item.hwndItem) ? ink
                 : highContrast_                ? GetSysColor(COLOR_GRAYTEXT)
                                                : RGB(120, 120, 120));
    }
    if (active && !highContrast_) {
        RECT underline{rect.left + px(9), rect.bottom - 2, rect.right - px(9), rect.bottom};
        const HBRUSH brush = CreateSolidBrush(accent_);
        FillRect(item.hDC, &underline, brush);
        DeleteObject(brush);
    }
    if (item.itemState & ODS_FOCUS) {
        InflateRect(&rect, -px(4), -px(3));
        DrawFocusRect(item.hDC, &rect);
    }
    RestoreDC(item.hDC, saved);
}

void App::drawIcon(HDC dc, int id, const RECT &rect, COLORREF color) {
    if (toolbarIcon(dc, id, rect, color, dpi_))
        return;
    const bool chrome = id == Minimize || id == Maximize || id == CloseWindow;
    const auto glyphFont = chrome ? windowIconFont_ : iconFont_;
    wchar_t glyph = 0;
    switch (id) {
    case File:
        glyph = 0xE7C3;
        break;
    case Open:
        glyph = 0xE8E5;
        break;
    case Reading:
        glyph = 0xE736;
        break;
    case Pin:
        glyph = 0xE718;
        break;
    case Save:
        glyph = 0xE74E;
        break;
    case Undo:
        glyph = 0xE7A7;
        break;
    case Redo:
        glyph = 0xE7A6;
        break;
    case Preferences:
        glyph = 0xE713;
        break;
    case Minimize:
        glyph = 0xE921;
        break;
    case Maximize:
        glyph = IsZoomed(window_) ? 0xE923 : 0xE922;
        break;
    case CloseWindow:
        glyph = 0xE8BB;
        break;
    }
    if (glyphFont && glyph) {
        const auto previous = SelectObject(dc, glyphFont);
        SetTextColor(dc, color);
        SetBkMode(dc, TRANSPARENT);
        RECT bounds = rect;
        DrawTextW(dc, &glyph, 1, &bounds, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
        SelectObject(dc, previous);
        return;
    }
    // Retain vector drawing when neither Windows icon font contains the required glyphs.
    const int cx = (rect.left + rect.right) / 2;
    const int cy = (rect.top + rect.bottom) / 2;
    const HPEN pen = CreatePen(PS_SOLID, std::max(1, px(1)), color);
    const auto oldPen = SelectObject(dc, pen);
    const auto oldBrush = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
    switch (id) {
    case File:
        DrawIconEx(dc, cx - px(9), cy - px(9), reinterpret_cast<HICON>(GetClassLongPtrW(window_, GCLP_HICON)),
                   px(18), px(18), 0, nullptr, DI_NORMAL);
        break;
    case Open:
        MoveToEx(dc, cx - px(6), cy + px(5), nullptr);
        LineTo(dc, cx - px(6), cy - px(5));
        LineTo(dc, cx - px(1), cy - px(5));
        LineTo(dc, cx + px(1), cy - px(3));
        LineTo(dc, cx + px(6), cy - px(3));
        LineTo(dc, cx + px(6), cy + px(5));
        LineTo(dc, cx - px(6), cy + px(5));
        MoveToEx(dc, cx - px(5), cy - px(1), nullptr);
        LineTo(dc, cx + px(5), cy - px(1));
        break;
    case Save:
        Rectangle(dc, cx - px(6), cy - px(6), cx + px(6), cy + px(6));
        Rectangle(dc, cx - px(3), cy - px(6), cx + px(3), cy - px(1));
        break;
    case Reading:
        Rectangle(dc, cx - px(6), cy - px(5), cx + px(6), cy + px(5));
        MoveToEx(dc, cx, cy - px(4), nullptr);
        LineTo(dc, cx, cy + px(4));
        break;
    case Pin:
        MoveToEx(dc, cx - px(3), cy - px(6), nullptr);
        LineTo(dc, cx + px(3), cy - px(6));
        LineTo(dc, cx + px(2), cy - px(4));
        LineTo(dc, cx + px(2), cy);
        LineTo(dc, cx + px(4), cy + px(2));
        LineTo(dc, cx - px(4), cy + px(2));
        LineTo(dc, cx - px(2), cy);
        LineTo(dc, cx - px(2), cy - px(4));
        LineTo(dc, cx - px(3), cy - px(6));
        MoveToEx(dc, cx, cy + px(2), nullptr);
        LineTo(dc, cx, cy + px(7));
        break;
    case Preferences:
        Ellipse(dc, cx - px(5), cy - px(5), cx + px(5), cy + px(5));
        Ellipse(dc, cx - px(2), cy - px(2), cx + px(2), cy + px(2));
        for (const POINT direction : {POINT{1, 0}, POINT{0, 1}, POINT{1, 1}, POINT{1, -1}}) {
            const int inner = direction.x && direction.y ? 3 : 5;
            const int outer = direction.x && direction.y ? 5 : 7;
            for (const int sign : {-1, 1}) {
                MoveToEx(dc, cx + sign * direction.x * px(inner), cy + sign * direction.y * px(inner),
                         nullptr);
                LineTo(dc, cx + sign * direction.x * px(outer), cy + sign * direction.y * px(outer));
            }
        }
        break;
    case Undo:
    case Redo: {
        const int direction = id == Undo ? 1 : -1;
        POINT points[]{{cx - direction * px(6), cy - px(2)},
                       {cx + direction * px(1), cy - px(2)},
                       {cx + direction * px(5), cy + px(2)},
                       {cx + direction * px(1), cy + px(6)}};
        Polyline(dc, points, 4);
        MoveToEx(dc, cx - direction * px(2), cy - px(6), nullptr);
        LineTo(dc, cx - direction * px(6), cy - px(2));
        LineTo(dc, cx - direction * px(2), cy + px(2));
        break;
    }
    case Minimize:
        MoveToEx(dc, cx - px(5), cy + px(2), nullptr);
        LineTo(dc, cx + px(5), cy + px(2));
        break;
    case Maximize:
        if (IsZoomed(window_)) {
            Rectangle(dc, cx - px(5), cy - px(5), cx + px(3), cy + px(3));
            MoveToEx(dc, cx - px(2), cy - px(2), nullptr);
            LineTo(dc, cx + px(5), cy - px(2));
            LineTo(dc, cx + px(5), cy + px(5));
            LineTo(dc, cx - px(2), cy + px(5));
            LineTo(dc, cx - px(2), cy - px(2));
        } else {
            Rectangle(dc, cx - px(5), cy - px(5), cx + px(5), cy + px(5));
        }
        break;
    case CloseWindow:
        MoveToEx(dc, cx - px(4), cy - px(4), nullptr);
        LineTo(dc, cx + px(4), cy + px(4));
        MoveToEx(dc, cx + px(4), cy - px(4), nullptr);
        LineTo(dc, cx - px(4), cy + px(4));
        break;
    }
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(pen);
}

void App::updateTitle() {
    updateCaption();
    updateStatus();
}

std::wstring App::caption() const {
    return document_.path.empty() ? L"Untitled" : document_.path.filename().wstring();
}

void App::updateCaption() {
    std::wstring title = caption();
    if (SendMessageW(editor_, EM_GETMODIFY, 0, 0) || formatDirty_)
        title += L" *";
    title += L" - OpenNotepad";
    SetWindowTextW(window_, title.c_str());
    InvalidateRect(window_, nullptr, FALSE);
}

void App::systemMenu(POINT point) {
    HMENU menu = GetSystemMenu(window_, FALSE);
    SetMenuDefaultItem(menu, SC_CLOSE, FALSE);
    const auto chosen = TrackPopupMenu(menu, TPM_RETURNCMD, point.x, point.y, 0, window_, nullptr);
    if (chosen)
        PostMessageW(window_, WM_SYSCOMMAND, chosen, 0);
}

void App::updateStatus() {
    if (statsDirty_ && editor_ && !loading_) {
        GETTEXTLENGTHEX length{GTL_PRECISE | GTL_NUMCHARS, 1200};
        const auto count = SendMessageW(editor_, EM_GETTEXTLENGTHEX, reinterpret_cast<WPARAM>(&length), 0);
        characters_ = static_cast<size_t>(std::max<LRESULT>(0, count));
        statsDirty_ = false;
    }
    if (editor_) {
        EnableWindow(GetDlgItem(window_, Undo), !reading_ && SendMessageW(editor_, EM_CANUNDO, 0, 0));
        EnableWindow(GetDlgItem(window_, Redo), !reading_ && SendMessageW(editor_, EM_CANREDO, 0, 0));
        EnableWindow(GetDlgItem(window_, Save), !document_.path.empty() || GetWindowTextLengthW(editor_) > 0);
        layoutStatus();
    }
    RECT client{};
    GetClientRect(window_, &client);
    RECT status{0, client.bottom - px(statusHeight), client.right, client.bottom};
    InvalidateRect(window_, &status, FALSE);
}

void App::setReading(bool value) {
    reading_ = value;
    SendMessageW(editor_, EM_SETREADONLY, reading_, 0);
    SetWindowTextW(GetDlgItem(window_, Reading), reading_ ? L"Edit text" : L"Read mode");
    if (findDialog_) {
        EnableWindow(GetDlgItem(findDialog_, IDC_REPLACE), !reading_);
        EnableWindow(GetDlgItem(findDialog_, IDC_REPLACE_ALL), !reading_);
        EnableWindow(GetDlgItem(findDialog_, IDC_REPLACEMENT), !reading_);
    }
    InvalidateRect(window_, nullptr, FALSE);
    SetFocus(editor_);
    updateStatus();
}

void App::showMenu(HMENU menu, HWND anchor) {
    RECT rect{};
    GetWindowRect(anchor, &rect);
    const UINT selected = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, rect.left,
                                         rect.bottom + px(6), 0, window_, nullptr);
    DestroyMenu(menu);
    if (selected)
        command(static_cast<int>(selected));
}

void App::fileMenu() {
    HMENU menu = CreatePopupMenu();
    menuItem(menu, New, L"New\tCtrl+N");
    menuItem(menu, Open, L"Open…\tCtrl+O");
    menuItem(menu, Save, L"Save\tCtrl+S");
    menuItem(menu, SaveAs, L"Save as…\tCtrl+Shift+S");
    menuItem(menu, RecoverDraft, L"Recover saved note…");
    if (!settings_.recent.empty()) {
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        HMENU recent = CreatePopupMenu();
        for (size_t i = 0; i < settings_.recent.size(); ++i) {
            auto name = settings_.recent[i].path.filename().wstring();
            size_t pos = 0;
            while ((pos = name.find(L'&', pos)) != std::wstring::npos) {
                name.insert(pos, 1, L'&');
                pos += 2;
            }
            menuItem(recent, RecentFirst + static_cast<UINT>(i), name.c_str());
        }
        submenu(menu, recent, L"Recent files");
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    menuItem(menu, Find, L"Find and replace…\tCtrl+F");
    HMENU encoding = CreatePopupMenu();
    for (int value = EncodingUtf8; value <= EncodingLegacy; ++value)
        menuItem(encoding, value, encodingName(static_cast<Encoding>(value - EncodingUtf8)),
                 value - EncodingUtf8 == static_cast<int>(document_.encoding));
    submenu(menu, encoding, L"Encoding");
    HMENU endings = CreatePopupMenu();
    for (int value = EndingCrLf; value <= EndingCr; ++value)
        menuItem(endings, value, lineEndingName(static_cast<LineEnding>(value - EndingCrLf)),
                 value - EndingCrLf == static_cast<int>(document_.lineEnding));
    submenu(menu, endings, L"Line endings");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    menuItem(menu, ClearHistory, L"Clear recent files", false, !settings_.recent.empty());
    menuItem(menu, About, L"About OpenNotepad");
    menuItem(menu, DefaultApps, L"Default apps...");
    menuItem(menu, Exit, L"Exit");
    showMenu(menu, GetDlgItem(window_, File));
}

void App::settingsDialog() {
    if (settingsWindow_) {
        DestroyWindow(settingsWindow_);
        settingsWindow_ = nullptr;
        return;
    }
    settingsWindow_ = CreateDialogParamW(instance_, MAKEINTRESOURCEW(IDD_SETTINGS), window_, settingsProc,
                                         reinterpret_cast<LPARAM>(this));
    if (settingsWindow_)
        ShowWindow(settingsWindow_, SW_SHOW);
}

void App::populateFonts(HWND dialog) {
    const auto fonts = Settings::fontNames();
    const auto combo = GetDlgItem(dialog, IDC_FONTS);
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (const auto &name : fonts)
        SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
    auto selected = SendMessageW(combo, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1),
                                 reinterpret_cast<LPARAM>(settings_.font.c_str()));
    if (selected == CB_ERR) {
        selected = SendMessageW(combo, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1),
                                reinterpret_cast<LPARAM>(L"Segoe UI"));
        if (selected == CB_ERR)
            selected = 0;
        settings_.font = fonts[static_cast<size_t>(selected)];
    }
    SendMessageW(combo, CB_SETCURSEL, selected, 0);
    SendMessageW(combo, CB_SETMINVISIBLE, 12, 0);
    const auto dc = GetDC(combo);
    int width = dialogPixels(dialog, 220, dpi_);
    if (dc) {
        const auto previous =
            SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(combo, WM_GETFONT, 0, 0)));
        for (const auto &name : fonts) {
            SIZE size{};
            GetTextExtentPoint32W(dc, name.c_str(), static_cast<int>(name.size()), &size);
            width = std::max(width, static_cast<int>(size.cx) + dialogPixels(dialog, 32, dpi_));
        }
        SelectObject(dc, previous);
        ReleaseDC(combo, dc);
    }
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(dialog, MONITOR_DEFAULTTONEAREST), &monitor);
    SendMessageW(combo, CB_SETDROPPEDWIDTH,
                 std::min(width, static_cast<int>(monitor.rcWork.right - monitor.rcWork.left) -
                                     dialogPixels(dialog, 16, dpi_)),
                 0);
}

void App::showNotice(std::wstring text) {
    notice_ = std::move(text);
    noticeUntil_ = GetTickCount64() + 4000;
    updateStatus();
}

int App::showMessage(HWND owner, const wchar_t *text, const wchar_t *title, UINT type, const wchar_t *yes,
                     const wchar_t *no) {
    stopSmoothScroll();
    FlagScope deciding(manualSaving_);
    MessageData data{this, owner ? owner : window_, text, title, type, yes, no};
    // Win32 disables the modal owner, not its other modeless dialogs. Those must
    // not replace text or alter settings while a save/discard decision is pending.
    DisabledDialogs disabled({findDialog_, settingsWindow_, defaultsWindow_}, data.owner);
    auto result = DialogBoxParamW(instance_, MAKEINTRESOURCEW(IDD_MESSAGE), data.owner, messageProc,
                                  reinterpret_cast<LPARAM>(&data));
    if (result == -1)
        result = ::MessageBoxW(data.owner, text, title, type);
    if (result != IDOK && result != IDYES && result != IDNO && result != IDCANCEL)
        return IDCANCEL;
    return static_cast<int>(result);
}

INT_PTR CALLBACK App::messageProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    auto data = reinterpret_cast<MessageData *>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (message == WM_INITDIALOG) {
        data = reinterpret_cast<MessageData *>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(data));
        auto &app = *data->app;
        SetWindowTextW(dialog, data->title);
        const auto body = windowsNewlines(data->text);
        SetDlgItemTextW(dialog, IDC_MESSAGE_TEXT, body.c_str());
        SendDlgItemMessageW(dialog, IDC_MESSAGE_DETAILS, EM_SETLIMITTEXT, 0, 0);
        SetDlgItemTextW(dialog, IDC_MESSAGE_DETAILS, body.c_str());
        SetDlgItemTextW(dialog, IDYES, data->yes);
        SetDlgItemTextW(dialog, IDNO, data->no);
        const auto buttons = data->type & MB_TYPEMASK;
        std::vector<int> shown = buttons == MB_YESNOCANCEL ? std::vector<int>{IDYES, IDNO, IDCANCEL}
                                 : buttons == MB_YESNO     ? std::vector<int>{IDYES, IDNO}
                                                           : std::vector<int>{IDOK};
        for (const int id : {IDOK, IDYES, IDNO, IDCANCEL})
            ShowWindow(GetDlgItem(dialog, id),
                       std::find(shown.begin(), shown.end(), id) != shown.end() ? SW_SHOW : SW_HIDE);
        const auto scale = [&](int value) { return dialogPixels(dialog, value, app.dpi_); };
        RECT client{}, outer{}, parent{};
        GetClientRect(dialog, &client);
        GetWindowRect(dialog, &outer);
        GetWindowRect(data->owner, &parent);
        const int frameWidth = outer.right - outer.left - client.right;
        const int frameHeight = outer.bottom - outer.top - client.bottom;
        MONITORINFO monitor{sizeof(monitor)};
        GetMonitorInfoW(MonitorFromWindow(data->owner, MONITOR_DEFAULTTONEAREST), &monitor);
        const int width =
            std::min(scale(440), static_cast<int>(monitor.rcWork.right - monitor.rcWork.left) - frameWidth);
        const int margin = scale(24);
        const int textLeft = margin;
        const int textWidth = std::max(scale(120), width - textLeft - margin);
        RECT measured{0, 0, std::max(1, textWidth - GetSystemMetrics(SM_CXVSCROLL) - scale(4)), 0};
        const auto dc = GetDC(dialog);
        if (dc) {
            const auto previous =
                SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(dialog, WM_GETFONT, 0, 0)));
            DrawTextW(dc, data->text, -1, &measured, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
            SelectObject(dc, previous);
            ReleaseDC(dialog, dc);
        }
        const int maxTextHeight =
            std::max(scale(48),
                     static_cast<int>(monitor.rcWork.bottom - monitor.rcWork.top) - frameHeight - scale(128));
        const int textHeight =
            std::clamp(static_cast<int>(measured.bottom) + scale(4), scale(24), maxTextHeight);
        const int height = textHeight + scale(104);
        const int windowWidth = width + frameWidth;
        const int windowHeight = height + frameHeight;
        const int x = std::clamp(parent.left + (parent.right - parent.left - windowWidth) / 2,
                                 monitor.rcWork.left, monitor.rcWork.right - windowWidth);
        const int y = std::clamp(parent.top + (parent.bottom - parent.top - windowHeight) / 2,
                                 monitor.rcWork.top, monitor.rcWork.bottom - windowHeight);
        SetWindowPos(dialog, nullptr, x, y, windowWidth, windowHeight, SWP_NOZORDER);
        MoveWindow(GetDlgItem(dialog, IDC_MESSAGE_TEXT), textLeft, margin, textWidth, textHeight, TRUE);
        MoveWindow(GetDlgItem(dialog, IDC_MESSAGE_DETAILS), textLeft, margin, textWidth, textHeight, TRUE);
        const bool longMessage = static_cast<int>(measured.bottom) + scale(4) > textHeight;
        ShowWindow(GetDlgItem(dialog, IDC_MESSAGE_TEXT), longMessage ? SW_HIDE : SW_SHOW);
        ShowWindow(GetDlgItem(dialog, IDC_MESSAGE_DETAILS), longMessage ? SW_SHOW : SW_HIDE);
        ShowScrollBar(GetDlgItem(dialog, IDC_MESSAGE_DETAILS), SB_VERT, longMessage);
        const int buttonWidth = scale(96), gap = scale(8);
        int left = width - margin - static_cast<int>(shown.size()) * (buttonWidth + gap) + gap;
        for (const auto id : shown) {
            MoveWindow(GetDlgItem(dialog, id), left, height - margin - scale(32), buttonWidth, scale(32),
                       TRUE);
            left += buttonWidth + gap;
        }
        app.themeDialog(dialog);
        const auto defaultIndex = std::min<size_t>((data->type & MB_DEFMASK) >> 8, shown.size() - 1);
        const auto defaultId = shown[defaultIndex];
        SendMessageW(dialog, DM_SETDEFID, defaultId, 0);
        SendDlgItemMessageW(dialog, defaultId, BM_SETSTYLE, BS_DEFPUSHBUTTON, TRUE);
        if (buttons == MB_YESNO)
            EnableMenuItem(GetSystemMenu(dialog, FALSE), SC_CLOSE, MF_BYCOMMAND | MF_GRAYED);
        SetFocus(GetDlgItem(dialog, defaultId));
        return FALSE;
    }
    if (!data)
        return FALSE;
    if (message == WM_SETTINGCHANGE || message == WM_SYSCOLORCHANGE || message == WM_THEMECHANGED) {
        data->app->updateColors();
        data->app->themeDialog(dialog);
    }
    const auto buttons = data->type & MB_TYPEMASK;
    if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wParam) == IDCANCEL)) {
        if (buttons != MB_YESNO)
            EndDialog(dialog, buttons == MB_OK ? IDOK : IDCANCEL);
        return TRUE;
    }
    if (message == WM_COMMAND && HIWORD(wParam) == BN_CLICKED) {
        const auto id = LOWORD(wParam);
        if ((id == IDOK || id == IDYES || id == IDNO) && IsWindowVisible(GetDlgItem(dialog, id))) {
            EndDialog(dialog, id);
            return TRUE;
        }
    }
    return data->app->dialogMessage(dialog, message, wParam, lParam);
}

void App::themeDialog(HWND dialog) {
    const BOOL dark = highContrast_ ? FALSE : TRUE;
    DwmSetWindowAttribute(dialog, 20, &dark, sizeof(dark));
    for (auto child = GetWindow(dialog, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        SetWindowTheme(child, highContrast_ ? nullptr : L"DarkMode_Explorer", nullptr);
        wchar_t name[32]{};
        GetClassNameW(child, name, 32);
        if (_wcsicmp(name, L"Edit") == 0 && GetDlgCtrlID(child) != IDC_MESSAGE_DETAILS)
            SetWindowSubclass(child, dialogEditProc, 1, reinterpret_cast<DWORD_PTR>(this));
        if (_wcsicmp(name, WC_LISTVIEWW) == 0) {
            ListView_SetBkColor(child, highContrast_ ? background_ : surface_);
            ListView_SetTextBkColor(child, highContrast_ ? background_ : surface_);
            ListView_SetTextColor(child, foreground_);
            SetWindowTheme(ListView_GetHeader(child), highContrast_ ? nullptr : L"DarkMode_ItemsView",
                           nullptr);
        }
    }
    RedrawWindow(dialog, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

INT_PTR App::dialogMessage(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_ERASEBKGND) {
        RECT client{};
        GetClientRect(dialog, &client);
        FillRect(reinterpret_cast<HDC>(wParam), &client, panelBrush_);
        return TRUE;
    }
    if (message == WM_CTLCOLOREDIT || message == WM_CTLCOLORSTATIC || message == WM_CTLCOLORDLG ||
        message == WM_CTLCOLORLISTBOX || message == WM_CTLCOLORBTN) {
        wchar_t name[32]{};
        if (message != WM_CTLCOLORDLG)
            GetClassNameW(reinterpret_cast<HWND>(lParam), name, 32);
        const bool input = _wcsicmp(name, L"Edit") == 0 &&
                           GetDlgCtrlID(reinterpret_cast<HWND>(lParam)) != IDC_MESSAGE_DETAILS;
        const bool disabled = message != WM_CTLCOLORDLG && !IsWindowEnabled(reinterpret_cast<HWND>(lParam));
        const auto dc = reinterpret_cast<HDC>(wParam);
        SetTextColor(dc, disabled ? (highContrast_ ? GetSysColor(COLOR_GRAYTEXT) : muted_) : foreground_);
        SetBkColor(dc, input ? surface_ : highContrast_ ? background_ : RGB(43, 43, 43));
        return reinterpret_cast<INT_PTR>(input ? surfaceBrush_ : panelBrush_);
    }
    if (!highContrast_ && message == WM_NOTIFY) {
        const auto header = reinterpret_cast<NMHDR *>(lParam);
        wchar_t name[32]{};
        GetClassNameW(header->hwndFrom, name, 32);
        if (header->code == NM_CUSTOMDRAW && _wcsicmp(name, L"Button") == 0) {
            const auto &item = *reinterpret_cast<NMCUSTOMDRAW *>(lParam);
            if (item.dwDrawStage != CDDS_PREPAINT)
                return FALSE;
            const auto button = item.hdr.hwndFrom;
            const bool enabled = IsWindowEnabled(button) != FALSE;
            const bool focused = GetFocus() == button;
            const bool pressed = (item.uItemState & CDIS_SELECTED) != 0;
            const auto style = GetWindowLongPtrW(button, GWL_STYLE) & BS_TYPEMASK;
            const bool checkbox = style == BS_AUTOCHECKBOX || style == BS_CHECKBOX;
            const auto scale = [&](int value) { return dialogPixels(dialog, value, dpi_); };
            const int saved = SaveDC(item.hdc);
            SelectObject(item.hdc, reinterpret_cast<HFONT>(SendMessageW(button, WM_GETFONT, 0, 0)));
            SetBkMode(item.hdc, TRANSPARENT);
            SetTextColor(item.hdc, enabled ? foreground_ : muted_);
            RECT text = item.rc;
            if (checkbox) {
                FillRect(item.hdc, &item.rc, panelBrush_);
                const int size = scale(14);
                RECT box{item.rc.left + scale(1), (item.rc.top + item.rc.bottom - size) / 2,
                         item.rc.left + scale(1) + size, (item.rc.top + item.rc.bottom + size) / 2};
                const bool checked = SendMessageW(button, BM_GETCHECK, 0, 0) == BST_CHECKED;
                const auto fill = CreateSolidBrush(checked && enabled ? accent_ : surface_);
                FillRect(item.hdc, &box, fill);
                DeleteObject(fill);
                const auto border = CreateSolidBrush(focused ? accent_ : RGB(128, 128, 128));
                FrameRect(item.hdc, &box, border);
                DeleteObject(border);
                if (checked) {
                    const auto pen = CreatePen(PS_SOLID, std::max(1, scale(2)), enabled ? surface_ : muted_);
                    const auto previous = SelectObject(item.hdc, pen);
                    const POINT tick[]{{box.left + scale(3), box.top + scale(7)},
                                       {box.left + scale(6), box.top + scale(10)},
                                       {box.left + scale(11), box.top + scale(4)}};
                    Polyline(item.hdc, tick, 3);
                    SelectObject(item.hdc, previous);
                    DeleteObject(pen);
                }
                text.left = box.right + scale(7);
            } else {
                const bool primary = enabled && style == BS_DEFPUSHBUTTON;
                const auto fill = CreateSolidBrush(primary                        ? accent_
                                                   : !enabled                     ? RGB(43, 43, 43)
                                                   : pressed                      ? RGB(70, 70, 70)
                                                   : (item.uItemState & CDIS_HOT) ? RGB(60, 60, 60)
                                                                                  : RGB(50, 50, 50));
                FillRect(item.hdc, &item.rc, panelBrush_);
                const auto border = CreatePen(PS_SOLID, std::max(1, scale(1)),
                                              focused || primary ? accent_ : RGB(80, 80, 80));
                const auto oldBrush = SelectObject(item.hdc, fill);
                const auto oldPen = SelectObject(item.hdc, border);
                RoundRect(item.hdc, item.rc.left, item.rc.top, item.rc.right, item.rc.bottom, scale(8),
                          scale(8));
                SelectObject(item.hdc, oldPen);
                SelectObject(item.hdc, oldBrush);
                DeleteObject(fill);
                DeleteObject(border);
                SetTextColor(item.hdc, primary ? surface_ : enabled ? foreground_ : muted_);
                text.left += scale(4);
                text.right -= scale(4);
            }
            const auto label = controlText(button);
            UINT flags = DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | (checkbox ? DT_LEFT : DT_CENTER);
            const auto state = SendMessageW(dialog, WM_QUERYUISTATE, 0, 0);
            if (state & UISF_HIDEACCEL)
                flags |= DT_HIDEPREFIX;
            DrawTextW(item.hdc, label.c_str(), -1, &text, flags);
            if (focused && !(state & UISF_HIDEFOCUS)) {
                InflateRect(&text, -scale(2), -scale(2));
                SetBkColor(item.hdc, RGB(43, 43, 43));
                DrawFocusRect(item.hdc, &text);
            }
            RestoreDC(item.hdc, saved);
            SetWindowLongPtrW(dialog, DWLP_MSGRESULT, CDRF_SKIPDEFAULT);
            return TRUE;
        }
    }
    return FALSE;
}

LRESULT CALLBACK App::dialogEditProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR,
                                     DWORD_PTR data) {
    auto &app = *reinterpret_cast<App *>(data);
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(window, dialogEditProc, 1);
        return DefSubclassProc(window, message, wParam, lParam);
    }
    const auto result = DefSubclassProc(window, message, wParam, lParam);
    if (!app.highContrast_ && (message == WM_NCPAINT || (message == WM_PRINT && (lParam & PRF_NONCLIENT)))) {
        const auto dc = message == WM_PRINT ? reinterpret_cast<HDC>(wParam) : GetWindowDC(window);
        RECT outer{}, client{};
        GetWindowRect(window, &outer);
        GetClientRect(window, &client);
        POINT origin{};
        ClientToScreen(window, &origin);
        OffsetRect(&client, origin.x - outer.left, origin.y - outer.top);
        OffsetRect(&outer, -outer.left, -outer.top);
        const RECT edges[]{{0, 0, outer.right, client.top},
                           {0, client.bottom, outer.right, outer.bottom},
                           {0, client.top, client.left, client.bottom},
                           {client.right, client.top, outer.right, client.bottom}};
        for (const auto &edge : edges)
            FillRect(dc, &edge, app.surfaceBrush_);
        const auto border = CreateSolidBrush(GetFocus() == window      ? app.accent_
                                             : IsWindowEnabled(window) ? RGB(128, 128, 128)
                                                                       : RGB(80, 80, 80));
        FrameRect(dc, &outer, border);
        DeleteObject(border);
        if (message != WM_PRINT)
            ReleaseDC(window, dc);
    }
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS || message == WM_ENABLE)
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME);
    return result;
}

bool App::persistSettings() {
    const bool previousError = settingsError_;
    settingsError_ = !settings_.save();
    if (settingsError_)
        saveState_ = L"Preferences could not be saved. Your documents and recovery drafts are unaffected.";
    else if (previousError)
        saveState_.clear();
    updateStatus();
    return !settingsError_;
}

void App::defaultApps() {
    if (defaultsWindow_) {
        ShowWindow(defaultsWindow_, SW_RESTORE);
        SetForegroundWindow(defaultsWindow_);
        refreshDefaultApps();
        return;
    }
    defaultsWindow_ = CreateDialogParamW(instance_, MAKEINTRESOURCEW(IDD_DEFAULTS), window_, defaultsProc,
                                         reinterpret_cast<LPARAM>(this));
    if (!defaultsWindow_) {
        showMessage(window_, L"The default file guide could not open. Windows Settings will open instead.",
                    L"Default apps", MB_OK | MB_ICONINFORMATION);
        openDefaultSettings();
        return;
    }
    ShowWindow(defaultsWindow_, SW_SHOW);
}

void App::layoutDefaultApps() {
    RECT client{};
    GetClientRect(defaultsWindow_, &client);
    const auto scale = [&](int value) { return dialogPixels(defaultsWindow_, value, dpi_); };
    const int margin = scale(16);
    const int width = std::max(0L, client.right - 2 * margin);
    const int bottom = client.bottom - margin - scale(28);
    const auto place = [&](int id, int x, int y, int w, int h) {
        MoveWindow(GetDlgItem(defaultsWindow_, id), x, y, std::max(0, w), std::max(0, h), TRUE);
    };
    place(IDC_DEFAULT_INTRO, margin, margin, width, scale(36));
    place(IDC_DEFAULT_STATUS, margin, scale(60), width, scale(20));
    place(IDC_DEFAULT_LIST, margin, scale(88), width, bottom - scale(112) - scale(88));
    place(IDC_DEFAULT_HINT, margin, bottom - scale(100), width, scale(48));
    place(IDC_DEFAULT_OPTIONAL, margin, bottom - scale(36), width, scale(24));
    place(IDC_DEFAULT_WINDOWS, client.right - margin - scale(368), bottom, scale(184), scale(28));
    place(IDC_DEFAULT_REFRESH, client.right - margin - scale(176), bottom, scale(88), scale(28));
    place(IDCANCEL, client.right - margin - scale(80), bottom, scale(80), scale(28));
    const auto list = GetDlgItem(defaultsWindow_, IDC_DEFAULT_LIST);
    ListView_SetColumnWidth(list, 0, scale(64));
    ListView_SetColumnWidth(list, 1, scale(124));
    ListView_SetColumnWidth(list, 2, std::max(scale(80), width - scale(320)));
    ListView_SetColumnWidth(list, 3, scale(104));
}

void App::refreshDefaultApps() {
    const auto list = GetDlgItem(defaultsWindow_, IDC_DEFAULT_LIST);
    const bool optional = IsDlgButtonChecked(defaultsWindow_, IDC_DEFAULT_OPTIONAL) == BST_CHECKED;
    const auto associations = Settings::fileAssociations();
    size_t recommended = 0, selected = 0;
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(list);
    for (const auto &association : associations) {
        const bool suggested = association.advice == AssociationAdvice::Recommended;
        if (suggested) {
            ++recommended;
            if (association.isDefault)
                ++selected;
        }
        if (!suggested && !optional)
            continue;
        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = ListView_GetItemCount(list);
        item.pszText = const_cast<LPWSTR>(association.extension);
        const int row = ListView_InsertItem(list, &item);
        const wchar_t *advice = suggested                                              ? L"Recommended"
                                : association.advice == AssociationAdvice::Spreadsheet ? L"Spreadsheet"
                                                                                       : L"Optional";
        ListView_SetItemText(list, row, 1, const_cast<LPWSTR>(advice));
        ListView_SetItemText(list, row, 2, const_cast<LPWSTR>(association.currentApp.c_str()));
        ListView_SetItemText(list, row, 3,
                             const_cast<LPWSTR>(association.isDefault ? L"Already set" : L"Your choice"));
    }
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list, nullptr, TRUE);
    const auto status = std::to_wstring(selected) + L" of " + std::to_wstring(recommended) +
                        L" recommended file types currently use OpenNotepad";
    SetDlgItemTextW(defaultsWindow_, IDC_DEFAULT_STATUS, status.c_str());
}

INT_PTR CALLBACK App::defaultsProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    auto app = reinterpret_cast<App *>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (message == WM_INITDIALOG) {
        app = reinterpret_cast<App *>(lParam);
        app->defaultsWindow_ = dialog;
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(app));
        const auto list = GetDlgItem(dialog, IDC_DEFAULT_LIST);
        ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
        const wchar_t *titles[]{L"Type", L"Recommendation", L"Current default", L"Status"};
        for (int i = 0; i < 4; ++i) {
            LVCOLUMNW column{};
            column.mask = LVCF_TEXT;
            column.pszText = const_cast<LPWSTR>(titles[i]);
            ListView_InsertColumn(list, i, &column);
        }
        RECT parent{}, bounds{};
        GetWindowRect(app->window_, &parent);
        GetWindowRect(dialog, &bounds);
        MONITORINFO monitor{sizeof(monitor)};
        GetMonitorInfoW(MonitorFromWindow(app->window_, MONITOR_DEFAULTTONEAREST), &monitor);
        const auto width = std::min(bounds.right - bounds.left, monitor.rcWork.right - monitor.rcWork.left);
        const auto height = std::min(bounds.bottom - bounds.top, monitor.rcWork.bottom - monitor.rcWork.top);
        const auto x = std::clamp(parent.left + (parent.right - parent.left - width) / 2, monitor.rcWork.left,
                                  monitor.rcWork.right - width);
        const auto y = std::clamp(parent.top + (parent.bottom - parent.top - height) / 2, monitor.rcWork.top,
                                  monitor.rcWork.bottom - height);
        SetWindowPos(dialog, nullptr, x, y, width, height, SWP_NOZORDER);
        app->themeDialog(dialog);
        app->layoutDefaultApps();
        app->refreshDefaultApps();
        return TRUE;
    }
    if (!app)
        return FALSE;
    if (message == WM_SIZE) {
        app->layoutDefaultApps();
        return TRUE;
    }
    if (message == WM_GETMINMAXINFO) {
        MONITORINFO monitor{sizeof(monitor)};
        GetMonitorInfoW(MonitorFromWindow(dialog, MONITOR_DEFAULTTONEAREST), &monitor);
        const auto info = reinterpret_cast<MINMAXINFO *>(lParam);
        info->ptMinTrackSize = {
            std::min<LONG>(dialogPixels(dialog, 600, app->dpi_), monitor.rcWork.right - monitor.rcWork.left),
            std::min<LONG>(dialogPixels(dialog, 460, app->dpi_), monitor.rcWork.bottom - monitor.rcWork.top)};
        return TRUE;
    }
    if (message == WM_ACTIVATE && LOWORD(wParam) != WA_INACTIVE)
        app->refreshDefaultApps();
    if (message == WM_COMMAND) {
        if (LOWORD(wParam) == IDC_DEFAULT_WINDOWS) {
            app->openDefaultSettings();
            return TRUE;
        }
        if (LOWORD(wParam) == IDC_DEFAULT_REFRESH || LOWORD(wParam) == IDC_DEFAULT_OPTIONAL) {
            app->refreshDefaultApps();
            return TRUE;
        }
    }
    if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wParam) == IDCANCEL)) {
        DestroyWindow(dialog);
        SetFocus(app->editor_);
        return TRUE;
    }
    if (message == WM_NCDESTROY)
        app->defaultsWindow_ = nullptr;
    return app->dialogMessage(dialog, message, wParam, lParam);
}

void App::openDefaultSettings() {
    auto result = reinterpret_cast<INT_PTR>(
        ShellExecuteW(window_, L"open", L"ms-settings:defaultapps?registeredAppUser=OpenNotepad", nullptr,
                      nullptr, SW_SHOWNORMAL));
    if (result <= 32)
        result = reinterpret_cast<INT_PTR>(
            ShellExecuteW(window_, L"open", L"ms-settings:defaultapps", nullptr, nullptr, SW_SHOWNORMAL));
    if (result <= 32)
        showMessage(window_,
                    L"Open Windows Settings > Apps > Default apps and choose OpenNotepad for the file types "
                    L"you want.",
                    L"Default apps", MB_OK | MB_ICONINFORMATION);
}

INT_PTR CALLBACK App::settingsProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    auto app = reinterpret_cast<App *>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (message == WM_INITDIALOG) {
        app = reinterpret_cast<App *>(lParam);
        app->settingsWindow_ = dialog;
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(app));
        app->populateFonts(dialog);
        for (int size = 10; size <= 48; ++size) {
            const auto label = std::to_wstring(size);
            SendDlgItemMessageW(dialog, IDC_SIZES, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        }
        SendDlgItemMessageW(dialog, IDC_SIZES, CB_SETCURSEL, app->settings_.fontSize - 10, 0);
        SendDlgItemMessageW(dialog, IDC_SPACING, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Compact"));
        SendDlgItemMessageW(dialog, IDC_SPACING, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Comfortable"));
        SendDlgItemMessageW(dialog, IDC_SPACING, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Airy"));
        SendDlgItemMessageW(dialog, IDC_SPACING, CB_SETCURSEL,
                            app->settings_.lineHeight == 120   ? 0
                            : app->settings_.lineHeight == 180 ? 2
                                                               : 1,
                            0);
        CheckDlgButton(dialog, IDC_WRAP, app->settings_.wrap ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_SMOOTH_SCROLL, app->settings_.smoothScroll ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(dialog, IDC_AUTOSAVE, app->settings_.autoSave ? BST_CHECKED : BST_UNCHECKED);
        RECT anchor{}, rect{};
        GetWindowRect(GetDlgItem(app->window_, Preferences), &anchor);
        GetWindowRect(dialog, &rect);
        MONITORINFO monitor{sizeof(monitor)};
        GetMonitorInfoW(MonitorFromWindow(app->window_, MONITOR_DEFAULTTONEAREST), &monitor);
        const LONG x =
            std::clamp(anchor.right - rect.right + rect.left, monitor.rcWork.left,
                       std::max(monitor.rcWork.left, monitor.rcWork.right - rect.right + rect.left));
        const LONG y = std::max(monitor.rcWork.top, std::min(anchor.bottom + app->px(4),
                                                             monitor.rcWork.bottom - rect.bottom + rect.top));
        SetWindowPos(dialog, HWND_TOP, x, y, 0, 0, SWP_NOSIZE);
        app->themeDialog(dialog);
        for (const int id : {IDC_FONTS, IDC_SIZES, IDC_SPACING}) {
            const auto combo = GetDlgItem(dialog, id);
            SetWindowSubclass(combo, comboProc, 1, reinterpret_cast<DWORD_PTR>(app));
            SendMessageW(combo, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), app->px(22));
            SendMessageW(combo, CB_SETITEMHEIGHT, 0, app->px(20));
        }
        return TRUE;
    }
    if (!app)
        return FALSE;
    if (message == WM_ACTIVATE && LOWORD(wParam) != WA_INACTIVE)
        app->populateFonts(dialog);
    if (const auto themed = app->dialogMessage(dialog, message, wParam, lParam))
        return themed;
    if (message == WM_DRAWITEM) {
        const auto &item = *reinterpret_cast<DRAWITEMSTRUCT *>(lParam);
        if (item.CtlType == ODT_COMBOBOX) {
            const bool selected = (item.itemState & ODS_SELECTED) != 0;
            const auto brush = CreateSolidBrush(selected             ? GetSysColor(COLOR_HIGHLIGHT)
                                                : app->highContrast_ ? app->background_
                                                                     : RGB(48, 48, 48));
            FillRect(item.hDC, &item.rcItem, brush);
            DeleteObject(brush);
            if (item.itemID != static_cast<UINT>(-1)) {
                const auto length = SendMessageW(item.hwndItem, CB_GETLBTEXTLEN, item.itemID, 0);
                if (length >= 0) {
                    std::wstring label(static_cast<size_t>(length) + 1, L'\0');
                    SendMessageW(item.hwndItem, CB_GETLBTEXT, item.itemID,
                                 reinterpret_cast<LPARAM>(label.data()));
                    SetBkMode(item.hDC, TRANSPARENT);
                    SetTextColor(item.hDC, selected ? GetSysColor(COLOR_HIGHLIGHTTEXT) : app->foreground_);
                    RECT rect = item.rcItem;
                    rect.left += app->px(8);
                    DrawTextW(item.hDC, label.c_str(), -1, &rect, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
                }
            }
            return TRUE;
        }
    }
    if (message == WM_CLOSE ||
        (message == WM_COMMAND && (LOWORD(wParam) == IDC_DONE || LOWORD(wParam) == IDCANCEL))) {
        app->settingsWindow_ = nullptr;
        DestroyWindow(dialog);
        SetFocus(app->editor_);
        return TRUE;
    }
    if (message == WM_NCDESTROY)
        app->settingsWindow_ = nullptr;
    if (message == WM_COMMAND) {
        if (LOWORD(wParam) == IDC_WINDOWS_FONTS) {
            const auto result = reinterpret_cast<INT_PTR>(
                ShellExecuteW(dialog, L"open", L"ms-settings:fonts", nullptr, nullptr, SW_SHOWNORMAL));
            if (result <= 32)
                app->showMessage(
                    dialog,
                    L"Install the downloaded font in Windows Settings > Personalization > Fonts. "
                    L"Installed fonts appear in this list automatically.",
                    L"Windows fonts", MB_OK | MB_ICONINFORMATION);
        } else if (LOWORD(wParam) == IDC_AUTOSAVE) {
            app->settings_.autoSave = IsDlgButtonChecked(dialog, IDC_AUTOSAVE) == BST_CHECKED;
            app->autoSaveError_ = false;
            app->persistSettings();
            if (app->settings_.autoSave)
                app->deadline_ = GetTickCount64() + 100;
            app->updateStatus();
        } else if (LOWORD(wParam) == IDC_SMOOTH_SCROLL) {
            app->stopSmoothScroll();
            app->settings_.smoothScroll = IsDlgButtonChecked(dialog, IDC_SMOOTH_SCROLL) == BST_CHECKED;
            app->persistSettings();
        } else if (LOWORD(wParam) == IDC_WRAP) {
            app->settings_.wrap = IsDlgButtonChecked(dialog, IDC_WRAP) == BST_CHECKED;
            app->applyAppearance();
        } else if (HIWORD(wParam) == CBN_SELCHANGE) {
            if (LOWORD(wParam) == IDC_FONTS) {
                const auto selected = controlText(GetDlgItem(dialog, IDC_FONTS));
                if (!selected.empty())
                    app->settings_.font = selected;
            } else if (LOWORD(wParam) == IDC_SIZES) {
                const auto selected = SendDlgItemMessageW(dialog, IDC_SIZES, CB_GETCURSEL, 0, 0);
                if (selected >= 0 && selected <= 38)
                    app->settings_.fontSize = 10 + static_cast<int>(selected);
            } else if (LOWORD(wParam) == IDC_SPACING) {
                const auto value = SendDlgItemMessageW(dialog, IDC_SPACING, CB_GETCURSEL, 0, 0);
                app->settings_.lineHeight = value == 0 ? 120 : value == 2 ? 180 : 150;
            }
            app->applyAppearance();
        }
    }
    return FALSE;
}

void App::command(int id) {
    stopSmoothScroll();
    if (id >= RecentFirst && id < RecentFirst + static_cast<int>(settings_.recent.size())) {
        const auto path = settings_.recent[static_cast<size_t>(id - RecentFirst)].path;
        if (confirmDiscard())
            open(path);
        return;
    }
    switch (id) {
    case File:
        fileMenu();
        break;
    case New:
        newDocument();
        break;
    case Open:
        chooseOpen();
        break;
    case Save:
        save();
        break;
    case SaveAs:
        save(true);
        break;
    case RecoverDraft:
        if (!openDraft(true))
            showNotice(L"No saved note");
        break;
    case Reading:
        setReading(!reading_);
        break;
    case Pin:
        pinned_ = !pinned_;
        SetWindowPos(window_, pinned_ ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowTextW(GetDlgItem(window_, Pin), pinned_ ? L"Unpin" : L"Pin");
        InvalidateRect(GetDlgItem(window_, Pin), nullptr, TRUE);
        break;
    case Preferences:
        settingsDialog();
        break;
    case AutoSaveSetting:
        if (!settingsError_ && !autoSaveError_ && GetTickCount64() < noticeUntil_) {
            noticeUntil_ = 0;
            updateStatus();
            break;
        }
        settings_.autoSave = !settings_.autoSave;
        autoSaveError_ = false;
        persistSettings();
        if (settingsWindow_)
            CheckDlgButton(settingsWindow_, IDC_AUTOSAVE, settings_.autoSave ? BST_CHECKED : BST_UNCHECKED);
        if (settings_.autoSave && (SendMessageW(editor_, EM_GETMODIFY, 0, 0) || formatDirty_))
            deadline_ = GetTickCount64() + 100;
        updateStatus();
        break;
    case Minimize:
        SendMessageW(window_, WM_SYSCOMMAND, SC_MINIMIZE, 0);
        break;
    case Maximize:
        SendMessageW(window_, WM_SYSCOMMAND, IsZoomed(window_) ? SC_RESTORE : SC_MAXIMIZE, 0);
        break;
    case CloseWindow:
        SendMessageW(window_, WM_CLOSE, 0, 0);
        break;
    case Find:
        showFind();
        break;
    case FindNext:
        findNext();
        break;
    case Undo:
        if (!reading_)
            SendMessageW(editor_, EM_UNDO, 0, 0);
        break;
    case Redo:
        if (!reading_)
            SendMessageW(editor_, EM_REDO, 0, 0);
        break;
    case Cut:
        if (!reading_)
            SendMessageW(editor_, WM_CUT, 0, 0);
        break;
    case Copy:
        SendMessageW(editor_, WM_COPY, 0, 0);
        break;
    case Paste:
        if (!reading_)
            SendMessageW(editor_, WM_PASTE, 0, 0);
        break;
    case SelectAll:
        SendMessageW(editor_, EM_SETSEL, 0, -1);
        break;
    case Wrap:
        settings_.wrap = !settings_.wrap;
        applyAppearance();
        break;
    case ZoomIn:
        zoom(1);
        break;
    case ZoomOut:
        zoom(-1);
        break;
    case ZoomReset:
        settings_.fontSize = Settings::defaultFontSize;
        applyAppearance();
        break;
    case FontSegoe:
        settings_.font = L"Segoe UI";
        applyAppearance();
        break;
    case FontGeorgia:
        settings_.font = L"Georgia";
        applyAppearance();
        break;
    case FontCambria:
        settings_.font = L"Cambria";
        applyAppearance();
        break;
    case SpacingCompact:
        settings_.lineHeight = 120;
        applyAppearance();
        break;
    case SpacingComfortable:
        settings_.lineHeight = 150;
        applyAppearance();
        break;
    case SpacingAiry:
        settings_.lineHeight = 180;
        applyAppearance();
        break;
    case ClearHistory:
        settings_.clearHistory();
        historyCleared_ = true;
        if (persistSettings())
            showNotice(L"History cleared");
        break;
    case About:
        showMessage(window_,
                    L"OpenNotepad 0.1.12\nNative text editor for Windows.\n\n"
                    L"MIT license. No accounts or telemetry.",
                    L"About OpenNotepad", MB_OK | MB_ICONINFORMATION);
        break;
    case DefaultApps:
        defaultApps();
        break;
    case Exit:
        SendMessageW(window_, WM_CLOSE, 0, 0);
        break;
    default:
        if (id >= EncodingUtf8 && id <= EncodingLegacy) {
            const auto encoding = static_cast<Encoding>(id - EncodingUtf8);
            if (encoding != document_.encoding) {
                document_.encoding = encoding;
                formatDirty_ = true;
                deadline_ = GetTickCount64() + 900;
                updateTitle();
            }
        } else if (id >= EndingCrLf && id <= EndingCr) {
            const auto ending = static_cast<LineEnding>(id - EndingCrLf);
            if (ending != document_.lineEnding) {
                document_.lineEnding = ending;
                formatDirty_ = true;
                deadline_ = GetTickCount64() + 900;
                updateTitle();
            }
        }
        break;
    }
    InvalidateRect(window_, nullptr, FALSE);
}

void App::showError(const std::exception &error) {
    const std::string message = error.what();
    std::wstring text(message.begin(), message.end());
    showMessage(window_, text.c_str(), L"OpenNotepad", MB_OK | MB_ICONWARNING);
}

std::wstring App::editorText() const {
    return plainEditorText(editor_);
}

void App::validateEditorText(const std::wstring &text) const {
    // RichEdit normalizes some Unicode characters even in plain-text mode. Probe an
    // isolated control first so a lossy import never replaces the current note/undo stack.
    struct Probe {
        HWND window;
        ~Probe() {
            if (window)
                DestroyWindow(window);
        }
    } probe{CreateWindowExW(0, MSFTEDIT_CLASS, L"", WS_POPUP | ES_MULTILINE, 0, 0, 1, 1, nullptr, nullptr,
                            instance_, nullptr)};
    if (!probe.window)
        throw std::runtime_error("The document could not be checked safely. Your current note was kept.");
    SendMessageW(probe.window, EM_SETTEXTMODE, TM_PLAINTEXT, 0);
    SendMessageW(probe.window, EM_EXLIMITTEXT, 0, static_cast<LPARAM>(maxFileBytes));
    const auto source = windowsNewlines(text);
    const SETTEXTEX options{ST_DEFAULT, 1200};
    const auto loaded = SendMessageW(probe.window, EM_SETTEXTEX, reinterpret_cast<WPARAM>(&options),
                                     reinterpret_cast<LPARAM>(source.c_str()));
    if ((!loaded && !source.empty()) || plainEditorText(probe.window) != normalizeNewlines(text))
        throw std::runtime_error(
            "This text contains characters the Windows editor cannot preserve.\n"
            "Use another editor for this file. Your current note and the original file were kept.");
}

void App::rememberPosition() {
    if (document_.path.empty() || historyCleared_)
        return;
    const auto line = SendMessageW(editor_, EM_GETFIRSTVISIBLELINE, 0, 0);
    const auto position = SendMessageW(editor_, EM_LINEINDEX, static_cast<WPARAM>(line), 0);
    settings_.remember(document_.path, static_cast<long>(std::max<LRESULT>(0, position)));
}

void App::open(const std::filesystem::path &path) {
    stopSmoothScroll();
    FlagScope opening(manualSaving_);
    try {
        Document next;
        try {
            next = Document::open(path);
        } catch (const LegacyEncodingRequired &) {
            if (showMessage(window_,
                            L"This file is not valid UTF-8. Try opening it as Windows-1252?\n\n"
                            L"No changes will be saved unless you choose Save.",
                            L"Choose text encoding", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
                return;
            next = Document::open(path, true);
        }
        validateEditorText(next.text);
        rememberPosition();
        const auto text = windowsNewlines(next.text);
        FlagScope loading(loading_);
        SendMessageW(editor_, EM_SETREADONLY, FALSE, 0);
        const SETTEXTEX options{ST_DEFAULT, 1200};
        const auto loaded = SendMessageW(editor_, EM_SETTEXTEX, reinterpret_cast<WPARAM>(&options),
                                         reinterpret_cast<LPARAM>(text.c_str()));
        if (!loaded && !text.empty()) {
            throw std::runtime_error("This file could not be loaded into the editor.");
        }
        document_ = std::move(next);
        historyCleared_ = false;
        formatDirty_ = false;
        autoSaveError_ = false;
        saveState_.clear();
        SendMessageW(editor_, EM_SETMODIFY, FALSE, 0);
        SendMessageW(editor_, EM_EMPTYUNDOBUFFER, 0, 0);
        loading_ = false;
        statsDirty_ = true;
        applyAppearance();
        const auto position = settings_.positionFor(document_.path);
        CHARRANGE selection{position, position};
        SendMessageW(editor_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&selection));
        SendMessageW(editor_, EM_SCROLLCARET, 0, 0);
        settings_.remember(document_.path, position);
        setReading(false);
        updateTitle();
        InvalidateRect(window_, nullptr, TRUE);
        // Cleanup failure must not interrupt the new document's editor/mode initialization.
        draft_.clear();
    } catch (const std::exception &error) {
        showError(error);
    }
}

bool App::openDraft(bool confirm) {
    try {
        DraftStore candidate;
        auto draft = candidate.recover();
        if (!draft)
            return false;
        validateEditorText(draft->text);
        if (confirm && !confirmDiscard())
            return true;
        rememberPosition();
        FlagScope loading(loading_);
        SendMessageW(editor_, EM_SETREADONLY, FALSE, 0);
        const auto text = windowsNewlines(draft->text);
        const SETTEXTEX options{ST_DEFAULT, 1200};
        const auto loaded = SendMessageW(editor_, EM_SETTEXTEX, reinterpret_cast<WPARAM>(&options),
                                         reinterpret_cast<LPARAM>(text.c_str()));
        if (!loaded && !text.empty())
            throw std::runtime_error("The saved note could not be loaded. Its recovery file was kept.");
        document_ = std::move(draft->document);
        formatDirty_ = draft->formatDirty;
        deadline_ = 0;
        autoSaveError_ = false;
        SendMessageW(editor_, EM_EMPTYUNDOBUFFER, 0, 0);
        SendMessageW(editor_, EM_SETMODIFY, TRUE, 0);
        // Adopt the replacement's lock before removing the old note's recovery data.
        draft_.swap(candidate);
        loading_ = false;
        statsDirty_ = true;
        applyAppearance();
        setReading(false);
        updateTitle();
        saveState_ = L"Recovered draft";
        updateStatus();
        candidate.clear();
        return true;
    } catch (const std::exception &error) {
        showError(error);
        // The error was reported; do not also claim that no saved note exists.
        return true;
    }
}

void App::chooseOpen() {
    if (!confirmDiscard())
        return;
    FlagScope choosing(manualSaving_);
    DisabledDialogs disabled({findDialog_, settingsWindow_, defaultsWindow_});
    std::vector<wchar_t> path(32768);
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window_;
    dialog.lpstrFilter = fileFilter;
    dialog.lpstrFile = path.data();
    dialog.nMaxFile = static_cast<DWORD>(path.size());
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&dialog))
        open(path.data());
}

bool App::save(bool saveAs) {
    if (manualSaving_)
        return false;
    FlagScope saving(manualSaving_);
    return saveDocument(saveAs);
}

bool App::saveDocument(bool saveAs) {
    auto target = document_.path;
    bool overwriteExternal = false;
    for (;;) {
        if (saveAs || target.empty()) {
            std::vector<wchar_t> path(32768);
            const auto name = target.empty() ? L"Untitled.txt" : target.filename().wstring();
            wcsncpy_s(path.data(), path.size(), name.c_str(), _TRUNCATE);
            OPENFILENAMEW dialog{};
            dialog.lStructSize = sizeof(dialog);
            dialog.hwndOwner = window_;
            dialog.lpstrFilter = fileFilter;
            dialog.lpstrFile = path.data();
            dialog.nMaxFile = static_cast<DWORD>(path.size());
            dialog.lpstrDefExt = L"txt";
            dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
            DisabledDialogs disabled({findDialog_, settingsWindow_, defaultsWindow_});
            if (!GetSaveFileNameW(&dialog))
                return false;
            target = path.data();
        }
        if (!document_.path.empty() &&
            _wcsicmp(std::filesystem::absolute(target).c_str(), document_.path.c_str()) == 0 &&
            document_.changedOnDisk()) {
            const int choice = showMessage(
                window_, L"This file changed in another app.\nOverwrite it or save a copy?", L"File changed",
                MB_YESNOCANCEL | MB_ICONWARNING | MB_DEFBUTTON3, L"&Overwrite", L"Save a &copy");
            if (choice == IDCANCEL)
                return false;
            if (choice == IDNO) {
                saveAs = true;
                continue;
            }
            overwriteExternal = true;
        }
        break;
    }
    try {
        const auto text = editorText();
        if (document_.mixedEndings && (text != document_.text || formatDirty_)) {
            std::wstring warning = L"This file uses mixed line endings. Saving these changes will use ";
            warning += lineEndingName(document_.lineEnding);
            warning += L" throughout. Continue?";
            if (showMessage(window_, warning.c_str(), L"Line endings",
                            MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
                return false;
        }
        document_.save(target, text, overwriteExternal);
        finishSave();
        return true;
    } catch (const std::exception &error) {
        showError(error);
        return false;
    }
}

void App::finishSave() {
    SendMessageW(editor_, EM_SETMODIFY, FALSE, 0);
    formatDirty_ = false;
    autoSaveError_ = false;
    saveState_ = L"Saved";
    noticeUntil_ = 0;
    try {
        draft_.clear();
    } catch (const std::exception &) {
        // The document is already committed. Failure to remove its recovery copy is
        // not a failed save and must not leave a dirty title or block closing.
        saveState_ = L"Saved; recovery copy kept";
        showNotice(saveState_);
    }
    rememberPosition();
    updateTitle();
}

bool App::confirmDiscard(bool *discard) {
    if (discard)
        *discard = false;
    if (!SendMessageW(editor_, EM_GETMODIFY, 0, 0) && !formatDirty_)
        return true;
    int choice;
    {
        FlagScope deciding(manualSaving_);
        choice = showMessage(window_, L"Save changes to this note?", L"Unsaved changes",
                             MB_YESNOCANCEL | MB_ICONQUESTION, L"&Save", L"&Discard");
    }
    if (choice == IDYES)
        return save();
    if (choice == IDNO && discard)
        *discard = true;
    return choice == IDNO;
}

bool App::autoSave() {
    if (autoSaving_ || loading_ || manualSaving_)
        return false;
    autoSaving_ = true;
    try {
        const auto text = editorText();
        draft_.save(document_, text, formatDirty_);
        if (document_.path.empty()) {
            saveState_ = L"Draft saved";
            autoSaveError_ = false;
            autoSaving_ = false;
            updateStatus();
            return true;
        }
        if (document_.changedOnDisk()) {
            saveState_ = L"File changed on disk — draft kept";
            autoSaveError_ = true;
            autoSaving_ = false;
            updateStatus();
            return true;
        }
        if (document_.mixedEndings && (text != document_.text || formatDirty_)) {
            saveState_ = L"Draft saved — confirm line endings";
            autoSaveError_ = true;
            autoSaving_ = false;
            updateStatus();
            return true;
        }
        document_.save(document_.path, text);
        finishSave();
        autoSaving_ = false;
        return true;
    } catch (...) {
        autoSaving_ = false;
        autoSaveError_ = true;
        saveState_ = L"Autosave failed. Use Save or Save as to keep your changes.";
        updateStatus();
        return false;
    }
}

void App::discardDraft() {
    draft_.clear();
    saveState_.clear();
}

void App::newDocument() {
    if (!confirmDiscard())
        return;
    rememberPosition();
    discardDraft();
    document_ = Document{};
    formatDirty_ = false;
    autoSaveError_ = false;
    saveState_.clear();
    loading_ = true;
    setReading(false);
    SetWindowTextW(editor_, L"");
    SendMessageW(editor_, EM_EMPTYUNDOBUFFER, 0, 0);
    SendMessageW(editor_, EM_SETMODIFY, FALSE, 0);
    loading_ = false;
    statsDirty_ = true;
    applyAppearance();
    updateTitle();
    InvalidateRect(window_, nullptr, TRUE);
}

void App::zoom(int delta) {
    settings_.fontSize = std::clamp(settings_.fontSize + delta, 10, 48);
    applyAppearance();
}

void App::stopSmoothScroll() {
    if (scroll_.active())
        KillTimer(window_, smoothScrollTimer);
    scroll_.stop();
    scrollDirection_ = 0;
}

bool App::smoothWheel(WPARAM wParam) {
    const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
    if (!settings_.smoothScroll || loading_ || manualSaving_ || IsIconic(window_) || delta == 0 ||
        delta % WHEEL_DELTA != 0 ||
        (GET_KEYSTATE_WPARAM(wParam) & (MK_CONTROL | MK_SHIFT | MK_LBUTTON | MK_MBUTTON | MK_RBUTTON)))
        return false;

    UINT lines = 0;
    if (!SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0) || lines == 0)
        return false;
    SCROLLINFO range{sizeof(range), SIF_RANGE | SIF_PAGE | SIF_POS};
    if (GetScrollInfo(editor_, SB_VERT, &range)) {
        const auto bottom =
            std::max<long long>(range.nMin, static_cast<long long>(range.nMax) - range.nPage + 1);
        if (bottom <= range.nMin)
            return false;
        if ((delta > 0 && range.nPos <= range.nMin) || (delta < 0 && range.nPos >= bottom)) {
            stopSmoothScroll();
            return true;
        }
    }

    POINT from{};
    SendMessageW(editor_, EM_GETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&from));
    const int direction = delta < 0 ? 1 : -1;
    const POINT base = scroll_.active() && direction == scrollDirection_ ? scroll_.target() : from;
    POINT target{};
    {
        FlagScope adjusting(adjustingScroll_);
        // Ask RichEdit for the destination using the system wheel distance and its own layout/limits.
        // Do not forward WM_MOUSEWHEEL: some RichEdit builds queue their own animation for that message.
        // Suppress painting while probing, then animate from the currently displayed position.
        SendMessageW(editor_, WM_SETREDRAW, FALSE, 0);
        SendMessageW(editor_, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&base));
        if (lines == WHEEL_PAGESCROLL) {
            for (int notch = 0; notch < std::abs(delta / WHEEL_DELTA); ++notch)
                SendMessageW(editor_, EM_SCROLL, delta < 0 ? SB_PAGEDOWN : SB_PAGEUP, 0);
        } else {
            const auto distance = -static_cast<long long>(delta / WHEEL_DELTA) * lines;
            const auto bounded = std::clamp<long long>(distance, LONG_MIN, LONG_MAX);
            SendMessageW(editor_, EM_LINESCROLL, 0, static_cast<LPARAM>(bounded));
        }
        SendMessageW(editor_, EM_GETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&target));
        SendMessageW(editor_, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&from));
        SendMessageW(editor_, WM_SETREDRAW, TRUE, 0);
    }
    RedrawWindow(editor_, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME);
    if (target.x != from.x || !systemAnimations_) {
        stopSmoothScroll();
        FlagScope adjusting(adjustingScroll_);
        SendMessageW(editor_, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&target));
        return true;
    }
    scroll_.start(from, target, GetTickCount64());
    scrollApplied_ = from;
    scrollDirection_ = direction;
    if (!scroll_.active()) {
        KillTimer(window_, smoothScrollTimer);
        scrollDirection_ = 0;
        return true;
    }
    if (!SetTimer(window_, smoothScrollTimer, 16, nullptr)) {
        stopSmoothScroll();
        FlagScope adjusting(adjustingScroll_);
        SendMessageW(editor_, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&target));
    }
    return true;
}

void App::animateScroll() {
    if (!scroll_.active() || !settings_.smoothScroll || !systemAnimations_ || loading_ || manualSaving_ ||
        IsIconic(window_)) {
        stopSmoothScroll();
        return;
    }
    POINT current{};
    SendMessageW(editor_, EM_GETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&current));
    if (current.x != scrollApplied_.x || current.y != scrollApplied_.y) {
        stopSmoothScroll();
        return;
    }
    const auto now = GetTickCount64();
    const auto position = scroll_.position(now);
    if (position.x != current.x || position.y != current.y) {
        FlagScope adjusting(adjustingScroll_);
        SendMessageW(editor_, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&position));
        SendMessageW(editor_, EM_GETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&scrollApplied_));
    }
    if (scroll_.finished(now))
        stopSmoothScroll();
}

LRESULT CALLBACK App::editProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR,
                               DWORD_PTR data) {
    auto &app = *reinterpret_cast<App *>(data);
    if (message == WM_MOUSEWHEEL && (GET_KEYSTATE_WPARAM(wParam) & MK_CONTROL)) {
        app.stopSmoothScroll();
        app.zoomWheelRemainder_ += GET_WHEEL_DELTA_WPARAM(wParam);
        const int notches = app.zoomWheelRemainder_ / WHEEL_DELTA;
        app.zoomWheelRemainder_ %= WHEEL_DELTA;
        if (notches)
            app.zoom(notches);
        return 0;
    }
    if (message == WM_KILLFOCUS || (message == WM_KEYUP && wParam == VK_CONTROL))
        app.zoomWheelRemainder_ = 0;
    if (message == WM_MOUSEWHEEL) {
        app.zoomWheelRemainder_ = 0;
        if (app.smoothWheel(wParam))
            return 0;
        app.stopSmoothScroll();
    }
    if (!app.adjustingScroll_) {
        switch (message) {
        case WM_KEYDOWN:
        case WM_CHAR:
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
        case WM_NCLBUTTONDOWN:
        case WM_KILLFOCUS:
        case WM_SIZE:
        case WM_MOUSEHWHEEL:
        case WM_VSCROLL:
        case WM_HSCROLL:
        case WM_SETTEXT:
        case WM_PASTE:
        case WM_CUT:
        case WM_CLEAR:
        case EM_SETTEXTEX:
        case EM_SETSEL:
        case EM_EXSETSEL:
        case EM_SETSCROLLPOS:
        case EM_SCROLL:
        case EM_LINESCROLL:
        case EM_SCROLLCARET:
        case EM_UNDO:
        case EM_REDO:
            app.stopSmoothScroll();
            break;
        }
    }
    if (message == WM_KEYDOWN && wParam == VK_ESCAPE && app.reading_) {
        app.setReading(false);
        return 0;
    }
    if (message == WM_CONTEXTMENU) {
        HMENU menu = CreatePopupMenu();
        menuItem(menu, Undo, L"Undo\tCtrl+Z", false, !app.reading_);
        menuItem(menu, Redo, L"Redo\tCtrl+Y", false, !app.reading_);
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        menuItem(menu, Cut, L"Cut\tCtrl+X", false, !app.reading_);
        menuItem(menu, Copy, L"Copy\tCtrl+C");
        menuItem(menu, Paste, L"Paste\tCtrl+V", false, !app.reading_);
        menuItem(menu, SelectAll, L"Select all\tCtrl+A");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        menuItem(menu, Find, L"Find and replace…\tCtrl+F");
        POINT point{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
        if (lParam == -1) {
            GetCaretPos(&point);
            ClientToScreen(window, &point);
        }
        const auto selected = TrackPopupMenu(menu, TPM_RETURNCMD, point.x, point.y, 0, app.window_, nullptr);
        DestroyMenu(menu);
        if (selected)
            app.command(static_cast<int>(selected));
        return 0;
    }
    return DefSubclassProc(window, message, wParam, lParam);
}

LRESULT CALLBACK App::buttonProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR,
                                 DWORD_PTR data) {
    auto &app = *reinterpret_cast<App *>(data);
    const int id = GetDlgCtrlID(window);
    if (message == WM_MOUSEMOVE) {
        TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, window, 0};
        TrackMouseEvent(&tracking);
        if (app.hovered_ != id) {
            if (app.hovered_)
                InvalidateRect(GetDlgItem(app.window_, app.hovered_), nullptr, FALSE);
            app.hovered_ = id;
            InvalidateRect(window, nullptr, FALSE);
        }
    } else if (message == WM_MOUSELEAVE && app.hovered_ == id) {
        app.hovered_ = 0;
        InvalidateRect(window, nullptr, FALSE);
    } else if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(window, buttonProc, 1);
    }
    const auto result = DefSubclassProc(window, message, wParam, lParam);
    // Only mouse activation returns typing to the editor. Keyboard users retain
    // toolbar navigation, and actions that opened a dialog keep its focus.
    if (message == WM_LBUTTONUP && GetFocus() == window)
        SetFocus(app.editor_);
    return result;
}

LRESULT CALLBACK App::comboProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR,
                                DWORD_PTR data) {
    auto &app = *reinterpret_cast<App *>(data);
    if (!app.highContrast_ && (message == WM_PAINT || message == WM_PRINTCLIENT)) {
        PAINTSTRUCT paint{};
        const auto dc = message == WM_PAINT ? BeginPaint(window, &paint) : reinterpret_cast<HDC>(wParam);
        const int saved = SaveDC(dc);
        RECT rect{};
        GetClientRect(window, &rect);
        const auto brush = CreateSolidBrush(RGB(48, 48, 48));
        FillRect(dc, &rect, brush);
        DeleteObject(brush);
        const auto border = CreateSolidBrush(GetFocus() == window ? app.accent_ : RGB(78, 78, 78));
        FrameRect(dc, &rect, border);
        DeleteObject(border);
        SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(window, WM_GETFONT, 0, 0)));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, app.foreground_);
        RECT text = rect;
        text.left += app.px(8);
        text.right -= app.px(26);
        const auto label = controlText(window);
        DrawTextW(dc, label.c_str(), -1, &text, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        const auto pen = CreatePen(PS_SOLID, std::max(1, app.px(1)), app.foreground_);
        const auto previous = SelectObject(dc, pen);
        const int x = rect.right - app.px(13);
        const int y = (rect.top + rect.bottom) / 2;
        MoveToEx(dc, x - app.px(3), y - app.px(1), nullptr);
        LineTo(dc, x, y + app.px(2));
        LineTo(dc, x + app.px(3), y - app.px(1));
        SelectObject(dc, previous);
        DeleteObject(pen);
        RestoreDC(dc, saved);
        if (message == WM_PAINT)
            EndPaint(window, &paint);
        return 0;
    }
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS)
        InvalidateRect(window, nullptr, FALSE);
    if (message == WM_NCDESTROY)
        RemoveWindowSubclass(window, comboProc, 1);
    return DefSubclassProc(window, message, wParam, lParam);
}

void App::showFind() {
    if (findDialog_) {
        SetForegroundWindow(findDialog_);
        SetFocus(GetDlgItem(findDialog_, IDC_SEARCH));
        return;
    }
    findDialog_ = CreateDialogParamW(instance_, MAKEINTRESOURCEW(IDD_FIND), window_, findProc,
                                     reinterpret_cast<LPARAM>(this));
    ShowWindow(findDialog_, SW_SHOW);
}

INT_PTR CALLBACK App::findProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    auto app = reinterpret_cast<App *>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (message == WM_INITDIALOG) {
        app = reinterpret_cast<App *>(lParam);
        app->findDialog_ = dialog;
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(app));
        SetDlgItemTextW(dialog, IDC_SEARCH, app->search_.c_str());
        SetDlgItemTextW(dialog, IDC_REPLACEMENT, app->replacement_.c_str());
        CheckDlgButton(dialog, IDC_MATCH_CASE, app->matchCase_ ? BST_CHECKED : BST_UNCHECKED);
        EnableWindow(GetDlgItem(dialog, IDC_REPLACE), !app->reading_);
        EnableWindow(GetDlgItem(dialog, IDC_REPLACE_ALL), !app->reading_);
        EnableWindow(GetDlgItem(dialog, IDC_REPLACEMENT), !app->reading_);
        SendDlgItemMessageW(dialog, IDC_SEARCH, EM_SETLIMITTEXT, 4096, 0);
        SendDlgItemMessageW(dialog, IDC_REPLACEMENT, EM_SETLIMITTEXT, 4096, 0);
        RECT parent{}, rect{};
        GetWindowRect(app->window_, &parent);
        GetWindowRect(dialog, &rect);
        MONITORINFO monitor{sizeof(monitor)};
        GetMonitorInfoW(MonitorFromWindow(app->window_, MONITOR_DEFAULTTONEAREST), &monitor);
        const auto width = rect.right - rect.left;
        const auto height = rect.bottom - rect.top;
        const auto x = std::clamp(parent.left + (parent.right - parent.left - width) / 2, monitor.rcWork.left,
                                  std::max(monitor.rcWork.left, monitor.rcWork.right - width));
        const auto y = std::clamp(parent.top + app->px(120), monitor.rcWork.top,
                                  std::max(monitor.rcWork.top, monitor.rcWork.bottom - height));
        SetWindowPos(dialog, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
        app->themeDialog(dialog);
        return TRUE;
    }
    if (!app)
        return FALSE;
    if (const auto themed = app->dialogMessage(dialog, message, wParam, lParam))
        return themed;
    if (message == WM_NCDESTROY)
        app->findDialog_ = nullptr;
    if (message == WM_COMMAND && HIWORD(wParam) == EN_CHANGE &&
        (LOWORD(wParam) == IDC_SEARCH || LOWORD(wParam) == IDC_REPLACEMENT))
        SetDlgItemTextW(dialog, IDC_FIND_STATUS, L"");
    if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wParam) == IDCANCEL)) {
        DestroyWindow(dialog);
        app->findDialog_ = nullptr;
        SetFocus(app->editor_);
        return TRUE;
    }
    if (message == WM_COMMAND && HIWORD(wParam) == BN_CLICKED) {
        app->search_ = controlText(GetDlgItem(dialog, IDC_SEARCH));
        app->replacement_ = controlText(GetDlgItem(dialog, IDC_REPLACEMENT));
        app->matchCase_ = IsDlgButtonChecked(dialog, IDC_MATCH_CASE) == BST_CHECKED;
        switch (LOWORD(wParam)) {
        case IDC_FIND_NEXT:
            app->findNext();
            return TRUE;
        case IDC_REPLACE:
            app->replaceSelection();
            return TRUE;
        case IDC_REPLACE_ALL:
            app->replaceAll();
            return TRUE;
        }
    }
    return FALSE;
}

bool App::findNext() {
    if (findDialog_) {
        search_ = controlText(GetDlgItem(findDialog_, IDC_SEARCH));
        matchCase_ = IsDlgButtonChecked(findDialog_, IDC_MATCH_CASE) == BST_CHECKED;
    }
    if (search_.empty()) {
        showFind();
        return false;
    }
    CHARRANGE selection{};
    SendMessageW(editor_, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&selection));
    FINDTEXTEXW query{};
    query.chrg = {selection.cpMax, -1};
    query.lpstrText = search_.c_str();
    const WPARAM flags = FR_DOWN | (matchCase_ ? FR_MATCHCASE : 0);
    auto found = SendMessageW(editor_, EM_FINDTEXTEXW, flags, reinterpret_cast<LPARAM>(&query));
    if (found < 0 && selection.cpMax > 0) {
        query.chrg = {0, selection.cpMax};
        found = SendMessageW(editor_, EM_FINDTEXTEXW, flags, reinterpret_cast<LPARAM>(&query));
    }
    if (found < 0) {
        if (findDialog_)
            SetDlgItemTextW(findDialog_, IDC_FIND_STATUS, L"No matches");
        else
            showNotice(L"No matches");
        return false;
    }
    if (findDialog_)
        SetDlgItemTextW(findDialog_, IDC_FIND_STATUS, L"");
    SendMessageW(editor_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&query.chrgText));
    SendMessageW(editor_, EM_SCROLLCARET, 0, 0);
    return true;
}

void App::replaceSelection() {
    if (reading_ || search_.empty())
        return;
    CHARRANGE selection{};
    SendMessageW(editor_, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&selection));
    std::wstring selected(static_cast<size_t>(selection.cpMax - selection.cpMin) + 1, L'\0');
    SendMessageW(editor_, EM_GETSELTEXT, 0, reinterpret_cast<LPARAM>(selected.data()));
    selected.resize(wcslen(selected.c_str()));
    const bool equal = matchCase_ ? selected == search_ : _wcsicmp(selected.c_str(), search_.c_str()) == 0;
    if (equal)
        SendMessageW(editor_, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(replacement_.c_str()));
    findNext();
}

void App::replaceAll() {
    if (reading_ || search_.empty())
        return;
    FINDTEXTEXW query{};
    query.chrg = {0, -1};
    query.lpstrText = search_.c_str();
    const WPARAM flags = FR_DOWN | (matchCase_ ? FR_MATCHCASE : 0);
    int count = 0;
    SendMessageW(editor_, WM_SETREDRAW, FALSE, 0);
    while (SendMessageW(editor_, EM_FINDTEXTEXW, flags, reinterpret_cast<LPARAM>(&query)) >= 0) {
        SendMessageW(editor_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&query.chrgText));
        SendMessageW(editor_, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(replacement_.c_str()));
        query.chrg = {query.chrgText.cpMin + static_cast<LONG>(replacement_.size()), -1};
        ++count;
    }
    SendMessageW(editor_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(editor_, nullptr, TRUE);
    const auto message =
        std::to_wstring(count) + (count == 1 ? L" replacement made." : L" replacements made.");
    if (findDialog_)
        SetDlgItemTextW(findDialog_, IDC_FIND_STATUS, message.c_str());
    else
        showNotice(message);
}

} // namespace onp
