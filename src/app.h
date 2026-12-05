#pragma once

#include "document.h"
#include "draft.h"
#include "scroll.h"
#include "settings.h"

#include <windows.h>

#include <string>
#include <vector>

namespace onp {

class App {
  public:
    explicit App(HINSTANCE instance);
    ~App();
    int run(int show, const std::filesystem::path &initialFile);

  private:
    static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK editProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                     DWORD_PTR data);
    static LRESULT CALLBACK buttonProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                       DWORD_PTR data);
    static INT_PTR CALLBACK findProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK comboProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                      DWORD_PTR data);
    static INT_PTR CALLBACK settingsProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam);
    static INT_PTR CALLBACK defaultsProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam);
    static INT_PTR CALLBACK messageProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK dialogEditProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                                           UINT_PTR id, DWORD_PTR data);
    LRESULT handle(UINT message, WPARAM wParam, LPARAM lParam);
    void createControls();
    void layout();
    void paint();
    void drawButton(const DRAWITEMSTRUCT &item);
    void drawIcon(HDC dc, int id, const RECT &rect, COLORREF color);
    void updateColors();
    void applyAppearance();
    void updateTitle();
    void updateStatus();
    void layoutStatus();
    void setReading(bool value);
    void command(int id);
    void fileMenu();
    void settingsDialog();
    void populateFonts(HWND dialog);
    int showMessage(HWND owner, const wchar_t *text, const wchar_t *title, UINT type,
                    const wchar_t *yes = L"&Yes", const wchar_t *no = L"&No");
    void showNotice(std::wstring text);
    void themeDialog(HWND dialog);
    INT_PTR dialogMessage(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam);
    bool persistSettings();
    void defaultApps();
    void openDefaultSettings();
    void refreshDefaultApps();
    void layoutDefaultApps();
    void showMenu(HMENU menu, HWND anchor);
    void open(const std::filesystem::path &path);
    bool openDraft(bool confirm = false);
    void chooseOpen();
    bool save(bool saveAs = false);
    bool saveDocument(bool saveAs);
    void finishSave();
    bool autoSave();
    bool confirmDiscard(bool *discard = nullptr);
    void newDocument();
    void discardDraft();
    std::wstring caption() const;
    void updateCaption();
    void systemMenu(POINT point);
    void showError(const std::exception &error);
    std::wstring editorText() const;
    void validateEditorText(const std::wstring &text) const;
    void rememberPosition();
    void showFind();
    bool findNext();
    void replaceSelection();
    void replaceAll();
    void zoom(int delta);
    bool smoothWheel(WPARAM wParam);
    void animateScroll();
    void stopSmoothScroll();
    int px(int value) const;

    HINSTANCE instance_;
    HWND window_ = nullptr;
    HWND editor_ = nullptr;
    HWND findDialog_ = nullptr;
    HWND settingsWindow_ = nullptr;
    HWND defaultsWindow_ = nullptr;
    HWND tooltip_ = nullptr;
    HMODULE richEdit_ = nullptr;
    HFONT uiFont_ = nullptr;
    HFONT titleFont_ = nullptr;
    HFONT iconFont_ = nullptr;
    HFONT windowIconFont_ = nullptr;
    HBRUSH backgroundBrush_ = nullptr;
    HBRUSH surfaceBrush_ = nullptr;
    HBRUSH panelBrush_ = nullptr;
    HACCEL accelerators_ = nullptr;
    std::vector<HWND> buttons_;
    std::vector<std::pair<RECT, std::wstring>> statusParts_;
    Document document_;
    DraftStore draft_;
    Settings settings_;
    ULONGLONG deadline_ = 0;
    ScrollAnimation scroll_;
    POINT scrollApplied_{};
    int scrollDirection_ = 0;
    int zoomWheelRemainder_ = 0;
    bool adjustingScroll_ = false;
    bool systemAnimations_ = true;
    std::wstring saveState_;
    std::wstring notice_;
    ULONGLONG noticeUntil_ = 0;
    bool reading_ = false;
    bool pinned_ = false;
    bool loading_ = false;
    bool formatDirty_ = false;
    bool autoSaving_ = false;
    bool manualSaving_ = false;
    bool autoSaveError_ = false;
    bool highContrast_ = false;
    bool historyCleared_ = false;
    bool settingsError_ = false;
    bool discardOnShutdown_ = false;
    int hovered_ = 0;
    int dpi_ = 96;
    COLORREF background_ = RGB(32, 32, 32);
    COLORREF surface_ = RGB(32, 32, 32);
    COLORREF foreground_ = RGB(225, 229, 235);
    COLORREF muted_ = RGB(157, 166, 181);
    COLORREF accent_ = RGB(232, 187, 112);
    std::wstring search_;
    std::wstring replacement_;
    bool matchCase_ = false;
    bool statsDirty_ = true;
    size_t characters_ = 0;
    std::wstring tooltipText_;
};

} // namespace onp
