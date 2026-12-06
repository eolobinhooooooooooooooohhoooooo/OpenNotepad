## OpenNotepad 0.1.12

- F3 now reads the current search text and Match case option immediately, without requiring a Find next button click first. Editing the query no longer keeps searching the old value.
- Modal confirmations and native Open/Save As pickers temporarily disable the other modeless application dialogs. Find/replace cannot change a captured document while a save/discard decision is pending.
- Dialogs return to their prior enabled state after confirming or cancelling; a previously disabled dialog stays disabled. Nested modal scopes preserve that state.
- Added regression coverage for live F3 queries, case sensitivity, modal save confirmation/cancellation, and cancelling native file pickers without modifying the current note.

## OpenNotepad 0.1.11

- Files now open ready for typing instead of silently entering read-only mode. Read mode remains available explicitly with Ctrl+R; Escape exits it. Opening alone still leaves the file unmodified.
- Toolbar button clicks return typing focus to the editor without overriding keyboard navigation or focus in dialogs.
- Application shortcuts, including F3 and Ctrl+S, are handled before the modeless Find window consumes them. Copy, paste, and undo in search fields retain native behavior.
- Added keyboard-readiness regression tests; existing read-mode protection tests now explicitly enable that optional mode.

## OpenNotepad 0.1.10

- A successfully committed document is no longer reported as a failed save when Windows temporarily prevents deletion of its recovery copy. Manual save and autosave share completion handling, update the clean title/modified state, and retain the recovery copy with nonblocking status feedback.
- A later successful save removes the retained copy and clears stale cleanup feedback.
- Added regression coverage for locked recovery cleanup and undo/redo across font, spacing, zoom, and word-wrap changes.

## OpenNotepad 0.1.9

- Validate plain-text imports in an isolated RichEdit control before replacing the current note. Files or drafts containing characters RichEdit rewrites (including Unicode paragraph/line separators and object/math markers) are refused rather than imported lossily; original files, notes, undo history, and recovery data remain intact.
- Require the exact release asset set, one unique checksum per payload, valid hashes, and no unexpected files. Publication names its five assets explicitly instead of using a wildcard.
- Add Unicode import/round-trip regressions and negative release-manifest tests for duplicate, missing, corrupted, malformed, unsafe, or unexpected assets.
- Installer lifecycle tests now refuse incomplete installations as well as working installations.

## OpenNotepad 0.1.8

- Cleaner app dialogs: short static messages, no stock question icons or input-box borders, rounded actions, and explicit Save/Discard/Cancel labels. About is concise.
- Removed routine result popups: search/replacement feedback stays inline, history/recovery notices use the status bar, and startup no longer asks about default apps. The guide remains available from File > Default apps; data-loss confirmations and actionable errors remain.
- Corrected Ctrl+wheel zoom: zero movement does nothing, precision deltas accumulate, and multiple notches retain their full distance. Releasing Ctrl or leaving the editor clears a partial gesture.
- Long lines now expose a working horizontal scrollbar when word wrap is off; wrapping explicitly hides it again on both current and older RichEdit versions without changing the document.
- Save-as conflict retries use a loop rather than recursive dialogs. Cancelling keeps both unsaved text and external changes intact.
- Moved large settings/file-picker buffers off the stack and check COM initialization before using Windows application services.
- Added an edge-case regression suite and enabled MSVC static analysis for application sources in x64 CI. Warnings remain errors.

## OpenNotepad 0.1.5

A compact title bar with action icons, a centered document title and window controls.

- Integrated one-row title and toolbar layout with neutral colors and settings panel.
- Redrawn toolbar actions use larger, consistently weighted rounded vector strokes with supersampled edges; Settings uses readable sliders instead of a tiny gear. Native window-control symbols and existing keyboard shortcuts are preserved.
- Optional 120 ms ease-out mouse-wheel smoothing uses native text layout and Windows wheel speed, with one timer only while moving. Precision input stays native; keyboard, scrollbar, zoom, resize, and document changes interrupt the animation. Windows reduced-animation preferences are respected.
- The font picker lists Windows-installed families, refreshes after font installation or returning to Settings, and includes an Install fonts shortcut. Downloaded TTF/OTF fonts must first be installed in Windows; no font files are copied or bundled by the app.
- Save/discard confirmations, errors, informational messages, and About now use the app's themed, keyboard-accessible dialogs. Default actions and safe cancellation are preserved; long messages remain selectable and scrollable. Windows-owned file pickers and Settings pages remain native.
- Larger, antialiased Windows toolbar icons, consistent 36-pixel action targets, rounded hover states, and a clearer title showing the document and app name. Native icon-font and vector fallbacks keep Windows 10 compatibility without downloading fonts. Existing document typography preferences are preserved.
- Autosave is on by default. Pause in typing to save; turn it off in Settings.
- Unsaved notes and external conflicts keep a local recovery draft. On the next launch, drafts are recovered as editable, still-unsaved text.
- Named files keep their encoding, BOM, and line endings during saves.
- Recovery, settings, toolbar geometry, and window controls are covered by automated UI checks.
- Each window has a separately locked draft. Damaged drafts are retained rather than deleted.
- Use File > Recover saved note to open remaining drafts; notes active in another window are skipped.
- Clearing recent files no longer restores the current file to history when the window closes.
- Clearing history also invalidates pending history in older windows, so closing another window does not restore the cleared list.
- Windows merge independent preference and recent-file changes instead of replacing each other's complete settings snapshots.
- A draft cleanup failure during file opening no longer leaves reading mode or autosave in an inconsistent state.
- Cancelled or failed Open operations and unavailable or damaged recovery candidates no longer remove the current note's recovery draft.
- Discarding a draft waits for a successful document switch, completed close confirmation, or confirmed Windows shutdown; cancelling those operations keeps crash recovery intact.
- Readers allow atomic replacement, so opening a document does not block another window's save. Concurrent reading and saving have a regression test.
- Unsupported control characters are rejected before replacing an existing file or creating a new one.
- Preferences are replaced atomically. A failed write keeps the previous settings and is reported instead of being silently ignored.
- First launch offers Windows Default Apps without forcing file associations. Start includes a searchable OpenNotepad (Notepad) shortcut.
- File > Default apps now opens an assisted guide with five recommended text formats, effective Windows defaults, optional configuration formats, and a direct Windows Settings button. CSV/TSV remain spreadsheet recommendations; link protocols are excluded. Windows confirmation is still required, with no unsupported bulk-association changes.
- Native dialog tests wait for enabled buttons and invoke their click notifications. Association checks compare the effective Windows ProgID rather than lazily resolved display names.
- The default-app offer is skipped when OpenNotepad is already selected for a supported format. Older windows cannot reset its saved dismissal when updating preferences.
- Pull requests and releases use the same build and installer validation, including version, architecture, payload hash, startup, and uninstall checks.
- Plain-text files with UTF-8, UTF-16, and explicit Windows-1252 support.
- Offline installer with automatic native x86/x64/ARM64 app selection.

Download **OpenNotepad-Setup.exe** for the normal installation. Portable ZIPs are optional; choose the one matching your Windows architecture.

This is an unsigned prerelease. Windows SmartScreen may display a warning. Windows 10 older builds and ARM64 hardware have not yet been runtime-tested; see the repository's compatibility notes. PDF/Office documents, rendered Markdown, and tabs are not included. Large-file loading is synchronous; files over 64 MB are rejected.
