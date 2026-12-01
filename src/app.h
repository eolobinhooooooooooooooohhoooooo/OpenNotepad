#pragma once

#include "document.h"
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
    static INT_PTR CALLBACK findProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT handle(UINT message, WPARAM wParam, LPARAM lParam);
    void createControls();
    void layout();
    void paint();
    void drawButton(const DRAWITEMSTRUCT &item);
    void updateColors();
    void applyAppearance();
    void updateTitle();
    void updateStatus();
    void setReading(bool value);
    void command(int id);
    void fileMenu();
    void settingsMenu();
    void showMenu(HMENU menu, HWND anchor);
    void open(const std::filesystem::path &path);
    void chooseOpen();
    bool save(bool saveAs = false);
    bool confirmDiscard();
    void newDocument();
    void showError(const std::exception &error);
    std::wstring editorText() const;
    void rememberPosition();
    void showFind();
    bool findNext();
    void replaceSelection();
    void replaceAll();
    void zoom(int delta);
    int px(int value) const;

    HINSTANCE instance_;
    HWND window_ = nullptr;
    HWND editor_ = nullptr;
    HWND findDialog_ = nullptr;
    HMODULE richEdit_ = nullptr;
    HFONT uiFont_ = nullptr;
    HFONT titleFont_ = nullptr;
    HFONT brandFont_ = nullptr;
    HBRUSH backgroundBrush_ = nullptr;
    HBRUSH surfaceBrush_ = nullptr;
    HACCEL accelerators_ = nullptr;
    std::vector<HWND> buttons_;
    Document document_;
    Settings settings_;
    bool reading_ = false;
    bool pinned_ = false;
    bool loading_ = false;
    bool formatDirty_ = false;
    bool highContrast_ = false;
    int dpi_ = 96;
    RECT page_{};
    COLORREF background_ = RGB(19, 22, 27);
    COLORREF surface_ = RGB(26, 30, 36);
    COLORREF foreground_ = RGB(225, 229, 235);
    COLORREF muted_ = RGB(157, 166, 181);
    COLORREF accent_ = RGB(232, 187, 112);
    std::wstring search_;
    std::wstring replacement_;
    bool matchCase_ = false;
};

} // namespace onp
