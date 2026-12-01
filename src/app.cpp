#include "app.h"
#include "resource.h"

#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <richedit.h>
#include <shellapi.h>
#include <uxtheme.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <limits>

namespace onp {
namespace {

enum Command {
    File = 200,
    New,
    Open,
    Save,
    SaveAs,
    Reading,
    Pin,
    Preferences,
    Find,
    FindNext,
    Undo,
    Redo,
    Cut,
    Copy,
    Paste,
    SelectAll,
    Wrap,
    ZoomIn,
    ZoomOut,
    ZoomReset,
    ClearHistory,
    FontSegoe,
    FontGeorgia,
    FontCambria,
    SpacingCompact,
    SpacingComfortable,
    SpacingAiry,
    WidthNarrow,
    WidthStandard,
    WidthFull,
    MarginSmall,
    MarginMedium,
    MarginLarge,
    EncodingUtf8,
    EncodingUtf8Bom,
    EncodingUtf16LE,
    EncodingUtf16BE,
    EncodingLegacy,
    EndingCrLf,
    EndingLf,
    EndingCr,
    About,
    Exit,
    RecentFirst = 400
};

constexpr wchar_t windowClass[] = L"OpenNotepad.MainWindow";
constexpr wchar_t fileFilter[] = L"Text "
                                 L"documents\0*.txt;*.text;*.log;*.md;*.markdown;*.csv;*.tsv;*.ini;*.cfg;*."
                                 L"conf;*.json;*.xml;*.yaml;*.yml\0"
                                 L"All files\0*.*\0";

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

HFONT font(int size, int dpi, int weight = FW_NORMAL) {
    return CreateFontW(-MulDiv(size, dpi, 72), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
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
    if (brandFont_)
        DeleteObject(brandFont_);
    if (backgroundBrush_)
        DeleteObject(backgroundBrush_);
    if (surfaceBrush_)
        DeleteObject(surfaceBrush_);
    if (richEdit_)
        FreeLibrary(richEdit_);
}

int App::px(int value) const {
    return MulDiv(value, dpi_, 96);
}

int App::run(int show, const std::filesystem::path &initialFile) {
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES};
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
    }
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (findDialog_ && IsDialogMessageW(findDialog_, &message))
            continue;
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
        DragAcceptFiles(window_, TRUE);
        SetTimer(window_, 1, 500, nullptr);
        return 0;
    case WM_SIZE:
        layout();
        InvalidateRect(window_, nullptr, FALSE);
        return 0;
    case WM_GETMINMAXINFO: {
        const auto info = reinterpret_cast<MINMAXINFO *>(lParam);
        info->ptMinTrackSize = {px(880), px(520)};
        return 0;
    }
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
            if (HIWORD(wParam) == EN_CHANGE && !loading_)
                updateTitle();
        } else {
            command(LOWORD(wParam));
        }
        return 0;
    case WM_NOTIFY:
        if (reinterpret_cast<NMHDR *>(lParam)->hwndFrom == editor_)
            updateStatus();
        return 0;
    case WM_TIMER:
        updateStatus();
        return 0;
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
        return confirmDiscard() ? TRUE : FALSE;
    case WM_CLOSE:
        if (!confirmDiscard())
            return 0;
        rememberPosition();
        if (!IsZoomed(window_) && !IsIconic(window_)) {
            RECT rect{};
            GetWindowRect(window_, &rect);
            settings_.windowWidth = MulDiv(rect.right - rect.left, 96, dpi_);
            settings_.windowHeight = MulDiv(rect.bottom - rect.top, 96, dpi_);
        }
        settings_.save();
        if (findDialog_)
            DestroyWindow(findDialog_);
        DestroyWindow(window_);
        return 0;
    case WM_DESTROY:
        KillTimer(window_, 1);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window_, message, wParam, lParam);
}

void App::createControls() {
    const std::array<std::pair<int, const wchar_t *>, 7> items{{{File, L"File"},
                                                                {Open, L"Open"},
                                                                {Save, L"Save"},
                                                                {Reading, L"Reading mode"},
                                                                {Pin, L"Pin"},
                                                                {Preferences, L"Settings"},
                                                                {New, L"New"}}};
    for (const auto &item : items) {
        const HWND button = CreateWindowExW(
            0, L"BUTTON", item.second, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, window_,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(item.first)), instance_, nullptr);
        buttons_.push_back(button);
    }
    editor_ = CreateWindowExW(0, MSFTEDIT_CLASS, L"",
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_NOHIDESEL |
                                  ES_WANTRETURN,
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
    HIGHCONTRASTW contrast{sizeof(contrast), 0, nullptr};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
    highContrast_ = (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
    background_ = highContrast_ ? GetSysColor(COLOR_WINDOW) : RGB(19, 22, 27);
    surface_ = highContrast_ ? GetSysColor(COLOR_WINDOW) : RGB(26, 30, 36);
    foreground_ = highContrast_ ? GetSysColor(COLOR_WINDOWTEXT) : RGB(225, 229, 235);
    muted_ = highContrast_ ? GetSysColor(COLOR_WINDOWTEXT) : RGB(157, 166, 181);
    accent_ = highContrast_ ? GetSysColor(COLOR_HIGHLIGHTTEXT) : RGB(232, 187, 112);
    if (backgroundBrush_)
        DeleteObject(backgroundBrush_);
    if (surfaceBrush_)
        DeleteObject(surfaceBrush_);
    backgroundBrush_ = CreateSolidBrush(background_);
    surfaceBrush_ = CreateSolidBrush(surface_);
    const BOOL dark = highContrast_ ? FALSE : TRUE;
    DwmSetWindowAttribute(window_, 20, &dark, sizeof(dark));
}

void App::applyAppearance() {
    if (uiFont_)
        DeleteObject(uiFont_);
    if (titleFont_)
        DeleteObject(titleFont_);
    if (brandFont_)
        DeleteObject(brandFont_);
    uiFont_ = font(10, dpi_);
    titleFont_ = font(21, dpi_, FW_SEMIBOLD);
    brandFont_ = font(12, dpi_, FW_SEMIBOLD);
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
        SetWindowTheme(editor_, highContrast_ ? nullptr : L"DarkMode_Explorer", nullptr);
        SendMessageW(editor_, WM_SETREDRAW, TRUE, 0);
        layout();
        InvalidateRect(editor_, nullptr, TRUE);
    }
    InvalidateRect(window_, nullptr, TRUE);
}

void App::layout() {
    if (!editor_)
        return;
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right;
    const int height = client.bottom;
    const auto place = [&](int id, int x, int w) {
        MoveWindow(GetDlgItem(window_, id), x, px(20), px(w), px(36), TRUE);
    };
    place(File, px(200), 52);
    place(Open, px(260), 64);
    place(Save, px(332), 64);
    place(Reading, width - px(336), 132);
    place(Pin, width - px(196), 64);
    place(Preferences, width - px(124), 100);
    ShowWindow(GetDlgItem(window_, New), SW_HIDE);
    const int margin = px(settings_.margin);
    const int desired = settings_.pageWidth ? px(settings_.pageWidth) : width - margin * 2;
    const int pageWidth = std::max(px(320), std::min(desired, width - margin * 2));
    page_ = {(width - pageWidth) / 2, px(164), (width + pageWidth) / 2, height - px(64)};
    MoveWindow(editor_, page_.left + px(24), page_.top + px(24), pageWidth - px(48),
               std::max<LONG>(px(80), page_.bottom - page_.top - px(48)), TRUE);
    RECT textRect{};
    GetClientRect(editor_, &textRect);
    textRect.right -= px(4);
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
    InvalidateRect(editor_, nullptr, TRUE);
}

void App::paint() {
    PAINTSTRUCT paint{};
    const HDC dc = BeginPaint(window_, &paint);
    RECT client{};
    GetClientRect(window_, &client);
    FillRect(dc, &client, backgroundBrush_);
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, brandFont_);
    SetTextColor(dc, foreground_);
    RECT brand{px(60), px(20), px(194), px(56)};
    DrawTextW(dc, L"OpenNotepad", -1, &brand, DT_SINGLELINE | DT_VCENTER);
    const auto icon = reinterpret_cast<HICON>(GetClassLongPtrW(window_, GCLP_HICON));
    DrawIconEx(dc, px(24), px(24), icon, px(28), px(28), 0, nullptr, DI_NORMAL);

    RECT divider{px(24), px(76), client.right - px(24), px(77)};
    const HBRUSH dividerBrush = CreateSolidBrush(highContrast_ ? foreground_ : RGB(42, 48, 57));
    FillRect(dc, &divider, dividerBrush);
    DeleteObject(dividerBrush);
    SelectObject(dc, titleFont_);
    RECT heading{page_.left, px(96), page_.right - px(110), px(134)};
    const std::wstring name = document_.path.empty() ? L"Untitled" : document_.path.stem().wstring();
    DrawTextW(dc, name.c_str(), -1, &heading, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    SelectObject(dc, uiFont_);
    SetTextColor(dc, muted_);
    RECT subtitle{page_.left, px(138), page_.right, px(158)};
    const auto description = reading_ ? L"READING  /  Read-only" : L"EDITING  /  Plain text";
    DrawTextW(dc, description, -1, &subtitle, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    FillRect(dc, &page_, surfaceBrush_);
    if (editor_ && GetWindowTextLengthW(editor_) == 0) {
        RECT hint{page_.left + px(28), page_.bottom + px(12), page_.right, page_.bottom + px(32)};
        DrawTextW(dc, L"Start typing, open a file, or drop one here.", -1, &hint,
                  DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    }
    RECT status{px(24), client.bottom - px(32), client.right - px(24), client.bottom - px(8)};
    std::wstring left = document_.path.empty() ? L"Untitled" : document_.path.filename().wstring();
    if (SendMessageW(editor_, EM_GETMODIFY, 0, 0) || formatDirty_)
        left += L"  •  Unsaved";
    DrawTextW(dc, left.c_str(), -1, &status, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    std::wstring right = encodingName(document_.encoding);
    right += L"   ·   ";
    right += document_.mixedEndings ? L"Mixed endings" : lineEndingName(document_.lineEnding);
    right += L"   ·   " + std::to_wstring(settings_.fontSize) + L" pt";
    if (reading_) {
        SCROLLINFO scroll{sizeof(scroll), SIF_ALL, 0, 0, 0, 0, 0};
        GetScrollInfo(editor_, SB_VERT, &scroll);
        const int range = scroll.nMax - static_cast<int>(scroll.nPage) + 1;
        const int progress = range > 0 ? std::clamp(scroll.nPos * 100 / range, 0, 100) : 100;
        right += L"   ·   " + std::to_wstring(progress) + L"%";
    }
    DrawTextW(dc, right.c_str(), -1, &status, DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
    EndPaint(window_, &paint);
}

void App::drawButton(const DRAWITEMSTRUCT &item) {
    FillRect(item.hDC, &item.rcItem, backgroundBrush_);
    const bool active = (item.CtlID == Reading && reading_) || (item.CtlID == Pin && pinned_);
    const bool pressed = (item.itemState & ODS_SELECTED) != 0;
    const COLORREF fill = highContrast_ ? GetSysColor(active ? COLOR_HIGHLIGHT : COLOR_BTNFACE)
                          : active      ? RGB(69, 55, 36)
                          : pressed     ? RGB(51, 58, 68)
                                        : RGB(31, 36, 43);
    const HBRUSH brush = CreateSolidBrush(fill);
    const HPEN pen = CreatePen(PS_SOLID, 1, fill);
    const auto oldBrush = SelectObject(item.hDC, brush);
    const auto oldPen = SelectObject(item.hDC, pen);
    RoundRect(item.hDC, item.rcItem.left, item.rcItem.top, item.rcItem.right, item.rcItem.bottom, px(10),
              px(10));
    SelectObject(item.hDC, oldBrush);
    SelectObject(item.hDC, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, highContrast_ ? GetSysColor(active ? COLOR_HIGHLIGHTTEXT : COLOR_BTNTEXT)
                           : active      ? accent_
                                         : foreground_);
    SelectObject(item.hDC, uiFont_);
    auto text = controlText(item.hwndItem);
    RECT rect = item.rcItem;
    DrawTextW(item.hDC, text.c_str(), -1, &rect, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
    if (item.itemState & ODS_FOCUS) {
        InflateRect(&rect, -px(4), -px(4));
        DrawFocusRect(item.hDC, &rect);
    }
}

void App::updateTitle() {
    std::wstring title = document_.path.empty() ? L"Untitled" : document_.path.filename().wstring();
    if (SendMessageW(editor_, EM_GETMODIFY, 0, 0) || formatDirty_)
        title += L" *";
    title += L" — OpenNotepad";
    SetWindowTextW(window_, title.c_str());
    updateStatus();
}

void App::updateStatus() {
    RECT client{};
    GetClientRect(window_, &client);
    RECT status{0, client.bottom - px(60), client.right, client.bottom};
    InvalidateRect(window_, &status, FALSE);
}

void App::setReading(bool value) {
    reading_ = value;
    SendMessageW(editor_, EM_SETREADONLY, reading_, 0);
    SetWindowTextW(GetDlgItem(window_, Reading), reading_ ? L"Edit text" : L"Reading mode");
    if (findDialog_) {
        EnableWindow(GetDlgItem(findDialog_, IDC_REPLACE), !reading_);
        EnableWindow(GetDlgItem(findDialog_, IDC_REPLACE_ALL), !reading_);
        EnableWindow(GetDlgItem(findDialog_, IDC_REPLACEMENT), !reading_);
    }
    InvalidateRect(window_, nullptr, FALSE);
    SetFocus(editor_);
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
    menuItem(menu, Exit, L"Exit");
    showMenu(menu, GetDlgItem(window_, File));
}

void App::settingsMenu() {
    HMENU menu = CreatePopupMenu();
    HMENU fonts = CreatePopupMenu();
    menuItem(fonts, FontSegoe, L"Segoe UI", settings_.font == L"Segoe UI");
    menuItem(fonts, FontGeorgia, L"Georgia", settings_.font == L"Georgia");
    menuItem(fonts, FontCambria, L"Cambria", settings_.font == L"Cambria");
    submenu(menu, fonts, L"Font");
    HMENU size = CreatePopupMenu();
    menuItem(size, ZoomIn, L"Increase\tCtrl++");
    menuItem(size, ZoomOut, L"Decrease\tCtrl+-");
    menuItem(size, ZoomReset, L"Reset to 17 pt\tCtrl+0");
    submenu(menu, size, L"Text size");
    HMENU spacing = CreatePopupMenu();
    menuItem(spacing, SpacingCompact, L"Compact", settings_.lineHeight == 120);
    menuItem(spacing, SpacingComfortable, L"Comfortable", settings_.lineHeight == 150);
    menuItem(spacing, SpacingAiry, L"Airy", settings_.lineHeight == 180);
    submenu(menu, spacing, L"Line spacing");
    HMENU width = CreatePopupMenu();
    menuItem(width, WidthNarrow, L"Narrow", settings_.pageWidth == 640);
    menuItem(width, WidthStandard, L"Standard", settings_.pageWidth == 860);
    menuItem(width, WidthFull, L"Full width", settings_.pageWidth == 0);
    submenu(menu, width, L"Reading width");
    HMENU margin = CreatePopupMenu();
    menuItem(margin, MarginSmall, L"Small", settings_.margin == 24);
    menuItem(margin, MarginMedium, L"Medium", settings_.margin == 48);
    menuItem(margin, MarginLarge, L"Large", settings_.margin == 80);
    submenu(menu, margin, L"Page margins");
    menuItem(menu, Wrap, L"Word wrap", settings_.wrap);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    HMENU encoding = CreatePopupMenu();
    for (int id = EncodingUtf8; id <= EncodingLegacy; ++id) {
        const auto value = static_cast<Encoding>(id - EncodingUtf8);
        menuItem(encoding, static_cast<UINT>(id), encodingName(value), document_.encoding == value);
    }
    submenu(menu, encoding, L"Save encoding");
    HMENU endings = CreatePopupMenu();
    menuItem(endings, EndingCrLf, L"Windows (CRLF)", document_.lineEnding == LineEnding::CrLf);
    menuItem(endings, EndingLf, L"Unix (LF)", document_.lineEnding == LineEnding::Lf);
    menuItem(endings, EndingCr, L"Classic Mac (CR)", document_.lineEnding == LineEnding::Cr);
    submenu(menu, endings, L"Save line endings");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    menuItem(menu, ClearHistory, L"Clear recent files and reading positions");
    menuItem(menu, About, L"About OpenNotepad");
    showMenu(menu, GetDlgItem(window_, Preferences));
}

void App::command(int id) {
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
        settingsMenu();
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
        settings_.fontSize = 17;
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
    case WidthNarrow:
        settings_.pageWidth = 640;
        layout();
        break;
    case WidthStandard:
        settings_.pageWidth = 860;
        layout();
        break;
    case WidthFull:
        settings_.pageWidth = 0;
        layout();
        break;
    case MarginSmall:
        settings_.margin = 24;
        layout();
        break;
    case MarginMedium:
        settings_.margin = 48;
        layout();
        break;
    case MarginLarge:
        settings_.margin = 80;
        layout();
        break;
    case ClearHistory:
        settings_.recent.clear();
        settings_.save();
        MessageBoxW(window_, L"Recent files and saved reading positions have been cleared.", L"OpenNotepad",
                    MB_OK | MB_ICONINFORMATION);
        break;
    case About:
        MessageBoxW(window_,
                    L"OpenNotepad 0.1.0\n\nA minimal, native Windows text reader and editor.\n"
                    L"Local files. No accounts, ads, telemetry, or AI.\n\nReleased under the MIT license.\n"
                    L"Independent project, not affiliated with Microsoft.\n\n"
                    L"Ctrl+R  Reading mode\nCtrl+Shift+T  Always on top\nCtrl+F  Find and replace\n"
                    L"Ctrl+mouse wheel  Text size",
                    L"About OpenNotepad", MB_OK | MB_ICONINFORMATION);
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
                updateTitle();
            }
        } else if (id >= EndingCrLf && id <= EndingCr) {
            const auto ending = static_cast<LineEnding>(id - EndingCrLf);
            if (ending != document_.lineEnding) {
                document_.lineEnding = ending;
                formatDirty_ = true;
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
    MessageBoxW(window_, text.c_str(), L"OpenNotepad", MB_OK | MB_ICONWARNING);
}

std::wstring App::editorText() const {
    GETTEXTLENGTHEX length{GTL_PRECISE | GTL_NUMCHARS, 1200};
    const auto count = SendMessageW(editor_, EM_GETTEXTLENGTHEX, reinterpret_cast<WPARAM>(&length), 0);
    if (count < 0)
        throw std::runtime_error("The text could not be read from the editor.");
    std::wstring text(static_cast<size_t>(count) + 1, L'\0');
    GETTEXTEX options{};
    options.cb = static_cast<DWORD>(text.size() * sizeof(wchar_t));
    options.codepage = 1200;
    const auto copied = SendMessageW(editor_, EM_GETTEXTEX, reinterpret_cast<WPARAM>(&options),
                                     reinterpret_cast<LPARAM>(text.data()));
    if (copied < 0)
        throw std::runtime_error("The document text could not be read completely.");
    text.resize(static_cast<size_t>(copied));
    return normalizeNewlines(text);
}

void App::rememberPosition() {
    if (document_.path.empty())
        return;
    const auto line = SendMessageW(editor_, EM_GETFIRSTVISIBLELINE, 0, 0);
    const auto position = SendMessageW(editor_, EM_LINEINDEX, static_cast<WPARAM>(line), 0);
    settings_.remember(document_.path, static_cast<long>(std::max<LRESULT>(0, position)));
}

void App::open(const std::filesystem::path &path) {
    try {
        Document next;
        try {
            next = Document::open(path);
        } catch (const LegacyEncodingRequired &) {
            if (MessageBoxW(window_,
                            L"This file is not valid UTF-8. Try opening it as Windows-1252?\n\n"
                            L"No changes will be saved unless you choose Save.",
                            L"Choose text encoding", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
                return;
            next = Document::open(path, true);
        }
        rememberPosition();
        const auto text = windowsNewlines(next.text);
        loading_ = true;
        SendMessageW(editor_, EM_SETREADONLY, FALSE, 0);
        const SETTEXTEX options{ST_DEFAULT, 1200};
        const auto loaded = SendMessageW(editor_, EM_SETTEXTEX, reinterpret_cast<WPARAM>(&options),
                                         reinterpret_cast<LPARAM>(text.c_str()));
        if (!loaded && !text.empty()) {
            loading_ = false;
            throw std::runtime_error("This file could not be loaded into the editor.");
        }
        document_ = std::move(next);
        formatDirty_ = false;
        SendMessageW(editor_, EM_SETMODIFY, FALSE, 0);
        SendMessageW(editor_, EM_EMPTYUNDOBUFFER, 0, 0);
        loading_ = false;
        applyAppearance();
        const auto position = settings_.positionFor(document_.path);
        CHARRANGE selection{position, position};
        SendMessageW(editor_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&selection));
        SendMessageW(editor_, EM_SCROLLCARET, 0, 0);
        settings_.remember(document_.path, position);
        setReading(true);
        updateTitle();
        InvalidateRect(window_, nullptr, TRUE);
    } catch (const std::exception &error) {
        showError(error);
    }
}

void App::chooseOpen() {
    if (!confirmDiscard())
        return;
    std::array<wchar_t, 32768> path{};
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
    auto target = document_.path;
    bool overwriteExternal = false;
    if (saveAs || target.empty()) {
        std::array<wchar_t, 32768> path{};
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
        if (!GetSaveFileNameW(&dialog))
            return false;
        target = path.data();
    }
    if (!document_.path.empty() &&
        _wcsicmp(std::filesystem::absolute(target).c_str(), document_.path.c_str()) == 0 &&
        document_.changedOnDisk()) {
        const int choice = MessageBoxW(
            window_,
            L"This file changed outside OpenNotepad.\n\n"
            L"Overwrite it with your text? Choose No to save a separate copy, or Cancel to return.",
            L"File changed", MB_YESNOCANCEL | MB_ICONWARNING | MB_DEFBUTTON3);
        if (choice == IDCANCEL)
            return false;
        if (choice == IDNO)
            return save(true);
        overwriteExternal = true;
    }
    try {
        const auto text = editorText();
        if (document_.mixedEndings && (text != document_.text || formatDirty_)) {
            std::wstring warning = L"This file uses mixed line endings. Saving these changes will use ";
            warning += lineEndingName(document_.lineEnding);
            warning += L" throughout. Continue?";
            if (MessageBoxW(window_, warning.c_str(), L"Line endings",
                            MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
                return false;
        }
        document_.save(target, text, overwriteExternal);
        SendMessageW(editor_, EM_SETMODIFY, FALSE, 0);
        formatDirty_ = false;
        rememberPosition();
        updateTitle();
        return true;
    } catch (const std::exception &error) {
        showError(error);
        return false;
    }
}

bool App::confirmDiscard() {
    if (!SendMessageW(editor_, EM_GETMODIFY, 0, 0) && !formatDirty_)
        return true;
    const auto choice = MessageBoxW(window_,
                                    L"Save your changes before continuing?\n\n"
                                    L"Choose No to discard them, or Cancel to keep working.",
                                    L"Unsaved changes", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (choice == IDYES)
        return save();
    return choice == IDNO;
}

void App::newDocument() {
    if (!confirmDiscard())
        return;
    rememberPosition();
    document_ = Document{};
    formatDirty_ = false;
    loading_ = true;
    setReading(false);
    SetWindowTextW(editor_, L"");
    SendMessageW(editor_, EM_EMPTYUNDOBUFFER, 0, 0);
    SendMessageW(editor_, EM_SETMODIFY, FALSE, 0);
    loading_ = false;
    applyAppearance();
    updateTitle();
    InvalidateRect(window_, nullptr, TRUE);
}

void App::zoom(int delta) {
    settings_.fontSize = std::clamp(settings_.fontSize + delta, 10, 48);
    applyAppearance();
}

LRESULT CALLBACK App::editProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR,
                               DWORD_PTR data) {
    auto &app = *reinterpret_cast<App *>(data);
    if (message == WM_MOUSEWHEEL && (GET_KEYSTATE_WPARAM(wParam) & MK_CONTROL)) {
        app.zoom(GET_WHEEL_DELTA_WPARAM(wParam) > 0 ? 1 : -1);
        return 0;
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
        SetWindowPos(dialog, nullptr, parent.left + (parent.right - parent.left - rect.right + rect.left) / 2,
                     parent.top + app->px(120), 0, 0, SWP_NOSIZE | SWP_NOZORDER);
        return TRUE;
    }
    if (!app)
        return FALSE;
    if (message == WM_CTLCOLOREDIT || message == WM_CTLCOLORSTATIC || message == WM_CTLCOLORDLG) {
        SetTextColor(reinterpret_cast<HDC>(wParam), app->foreground_);
        SetBkColor(reinterpret_cast<HDC>(wParam), app->surface_);
        return reinterpret_cast<INT_PTR>(app->surfaceBrush_);
    }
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
        MessageBoxW(findDialog_ ? findDialog_ : window_, L"No matching text was found.", L"Find",
                    MB_OK | MB_ICONINFORMATION);
        return false;
    }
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
    MessageBoxW(findDialog_, message.c_str(), L"Replace all", MB_OK | MB_ICONINFORMATION);
}

} // namespace onp
