## OpenNotepad 0.1.3

A compact title bar with action icons, a centered document title and window controls.

- Integrated one-row title and toolbar layout with neutral colors and settings panel.
- Autosave is on by default. Pause in typing to save; turn it off in Settings.
- Unsaved notes and external conflicts keep a local recovery draft. On the next launch, drafts are recovered as editable, still-unsaved text.
- Named files keep their encoding, BOM, and line endings during saves.
- Recovery, settings, toolbar geometry, and window controls are covered by automated UI checks.
- Each window has a separately locked draft. Damaged drafts are retained rather than deleted.
- Use File > Recover saved note to open remaining drafts; notes active in another window are skipped.
- Clearing recent files no longer restores the current file to history when the window closes.
- Plain-text files with UTF-8, UTF-16, and explicit Windows-1252 support.
- Offline installer with automatic native x86/x64/ARM64 app selection.

Download **OpenNotepad-Setup.exe** for the normal installation. Portable ZIPs are optional; choose the one matching your Windows architecture.

This is an unsigned prerelease. Windows SmartScreen may display a warning. Windows 10 older builds and ARM64 hardware have not yet been runtime-tested; see the repository's compatibility notes. PDF/Office documents, rendered Markdown, and tabs are not included. Large-file loading is synchronous; files over 64 MB are rejected.
