# Compatibility

## Windows

OpenNotepad uses C++17, Win32, and the Windows RichEdit control. The MSVC runtime is statically linked. The installer carries x86, x64, and ARM64 application builds and does not download dependencies.

| System | Intended architecture | Validation |
| --- | --- | --- |
| Windows 11, build 26300 | x64 | 250 document/preferences/animation, 459 recovery, 328 UI/dialog/default-guide, 87 failure-path, 36 smooth-scroll, 126 edge-case, and 11 release-asset checks passed; MSVC static analysis clean |
| Windows 11, build 26300 | x86 under WOW64 | Build and the same 1297 automated checks passed |
| Windows 10, build 10240 and later | x86 / x64 | API baseline targeted; OS runtime testing pending |
| Windows 10 / 11 on ARM | ARM64 | Native binary cross-built in CI; hardware runtime testing pending |

This initial release does not claim that every Windows build has been tested. Windows S mode, enterprise application policies, or Windows SmartScreen may restrict unsigned desktop executables. The installer itself may use Windows' x86 emulation on ARM, but installs the native ARM64 application.

The x64 document, recovery, and UI suites also passed in a separate AddressSanitizer build with allocation/deallocation mismatch checks enabled. This instrumented development build is not packaged or installed; release binaries retain their normal dependency-free runtime configuration.

The x64 executable's import table contains only Windows system libraries; it does not import a separate MSVC or .NET runtime. Local installer tests confirmed that the Start menu entry and Open with registration are added and removed, while preferences, the default `.txt` association, and the system Notepad remain unchanged. These are current-account checks, not a clean-machine or every-build certification. Manual Narrator, high-contrast, and multi-monitor/DPI coverage is still pending.

The installer registers **OpenNotepad (Notepad)** in Start and registers supported text extensions with Windows Default Apps. Search availability depends on Windows indexing and policy; the application never replaces `notepad.exe`. Startup is quiet; the assisted default-file guide opens only from File > Default apps. The guide recommends `.txt`, `.text`, `.log`, `.md`, and `.markdown`, shows current effective defaults, and refreshes when activated or when Refresh is selected. Configuration formats are optional; CSV/TSV are marked as spreadsheet formats. Markdown remains plain text. No website, email, or other link protocols are registered.

The guide's **Open Windows settings** button uses the official Default Apps URI. Windows 11 versions with the supported URI open the OpenNotepad-specific page; older Windows versions may open the general Default Apps page. File associations change only after the user confirms them in Windows. There is no supported bulk-setting API for this editor on Windows 10/11; the guide does not bypass UserChoice protection, simulate confirmations, or promise a one-click change for every extension. See Microsoft's [current settings integration](https://learn.microsoft.com/en-us/windows/apps/develop/launch/launch-default-apps-settings) and [deprecated bulk API](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nf-shobjidl_core-iapplicationassociationregistration-setappasdefaultall).

Preferences are written to a flushed temporary file and atomically replaced. A failed write preserves the previous settings and is reported in the app; closing after a preference failure requires confirmation. These preferences are separate from document and recovery data.

Toolbar actions use a consistent vector set on a 24-pixel canvas, with approximately 18–20-pixel visible shapes and 1.75-pixel rounded strokes. Four-times supersampling smooths the edges at every DPI; button targets and title-bar height remain 36 pixels. Settings uses three sliders rather than a crowded small gear. Windows icon fonts and basic vector drawings remain fallbacks if rendering resources cannot be allocated; window controls retain their standard Windows symbols. No fonts or icon packs are downloaded or bundled. The centered title uses a separate 11-point Segoe UI font; document font and size preferences are unchanged. High-contrast hover states use Windows highlight colors. Repeated appearance changes have a GDI-resource regression check.

The font picker enumerates Windows-installed families, including fonts installed for the current user. It refreshes on WM_FONTCHANGE and when Settings becomes active, while preserving the selection. Install downloaded TTF/OTF fonts in Windows first; the Install fonts button opens the official Windows font settings. The application does not copy fonts into its installation or document folders.

Application-owned confirmations, errors, and About use a dark/high-contrast palette with concise text and rounded action buttons. Short messages use static text without input borders, scrollbars, tab stops, or stock question icons; only oversized messages use a selectable scrolling text control. Save/Discard/Cancel and Overwrite/Save a copy/Cancel labels make the consequences explicit; safe default actions remain unchanged. Search and replace results stay inside the Find window. Clearing history or finding no recoverable draft uses brief status feedback, not a modal message. Native Windows file pickers and Settings pages follow Windows styling; startup errors or failure to create the app's dialog may use a last-resort system message box.

While a modal confirmation or native Open/Save As picker is active, other modeless application dialogs are temporarily disabled so replacement/settings actions cannot change the pending operation. Their prior enabled states are restored on completion or cancellation; nested modal operations do not re-enable already disabled windows. F3 reads the current Find input and case option, including changes made since the last button click.

Smooth scrolling is optional in Settings and defaults on. Whole-notch vertical wheel input uses a bounded 120 ms cubic ease-out, system wheel-line/page settings, and RichEdit's own clamping and layout. A single 16 ms animation timer exists only while moving; no animation timer runs at rest. Fractional/precision input is passed through without an additional animation. Ctrl+wheel still zooms. Typing, caret navigation, direct scrollbar input, focus loss, resizing, and document changes cancel pending animation. Disabling Windows client-area animations prevents the app's wheel animation. No scroll snapshots, animation logs, or extra runtime dependencies are created.

Windows merge preference changes under a shared write lock: an older window does not overwrite unrelated changes made in another window. Explicit changes to the same preference use the last successful save. Clearing recent history invalidates older windows' pending history and reading positions, so closing them does not restore the cleared list. A successful save refreshes that window's preferences and history baseline.

## Files

- Supported: plain text, including `.txt`, `.text`, `.md`, `.markdown`, `.log`, `.csv`, `.tsv`, `.ini`, `.cfg`, `.conf`, `.json`, `.xml`, `.yaml`, and `.yml`.
- CSV/TSV open as text, not a spreadsheet. Markdown is not rendered.
- Encodings: strict UTF-8 with or without BOM, UTF-16 LE/BE with BOM, and explicit Windows-1252 fallback.
- Before importing a file or recovery draft, an isolated RichEdit control checks that the text survives exactly (apart from supported newline normalization). Unicode line/paragraph separators, object markers, and math delimiters that the current Windows editor rewrites are refused rather than silently altered. Rejection preserves the current note, undo history, original file, and recovery data. This check adds a temporary in-memory control; it creates no files or logs.
- Likely binary files, UTF-32, invalid Unicode, and files over 64 MB are rejected. Control-character detection is a heuristic; some text logs containing terminal control sequences are intentionally rejected.
- Unchanged mixed-line-ending files round-trip byte-for-byte. Saving edited mixed-ending text asks before normalizing to the selected line ending.
- The file limit is a safety cap, not a guarantee of smooth editing near 64 MB. Large-file loading is synchronous in this first release; use a dedicated large-file viewer if responsiveness is important.
- One document per window. Separate windows keep independent recovery drafts.
- Files open in editable mode without changing their contents merely by opening. Ctrl+R explicitly toggles read-only mode; Escape exits it. Mouse toolbar actions return typing focus to the editor unless an action opened a dialog. Keyboard toolbar navigation remains native. Application shortcuts also work from the modeless Find window; field editing shortcuts are left to the native input control.
- Turning word wrap off exposes a horizontal scrollbar for long lines; turning it on hides the bar. Ctrl+wheel zoom respects zero, partial, and multiple wheel notches without changing the document text.
- Recent files and reading positions are local and clearable.
- Autosave waits for a short typing pause and is on by default. It saves named files in place and keeps unsaved notes as local drafts.
- A document save remains successful if only recovery-copy deletion fails. The editor clears its modified state and reports "Saved; recovery copy kept" without a blocking error. The copy remains protected; saving again after the lock clears removes it and clears the temporary notice.
- A file changed by another program is not overwritten automatically; the draft is retained. Choose Save and confirm, or Save as.
- A draft is recovered at the next launch without a file argument. Use File > Recover saved note for remaining drafts. Recovered text stays marked as unsaved. A recovered conflict is detached from the changed original.
- Mixed line endings are not normalized by autosave; the manual Save confirmation still applies.
- Turning autosave off keeps the normal close prompt.
- Recovery writes and named-file saves run synchronously after a typing pause. Keep explicit backups for important work; edits made since the last completed autosave can still be lost in a crash.
- Cancelled or failed file switches, unavailable or damaged recovery candidates, interrupted close confirmations, and cancelled Windows shutdowns preserve the current note's recovery draft. Explicitly discarded drafts are removed only when the replacement, close, or shutdown is committed.
- No PDF, DOCX, RTF, or EPUB support in this release.
