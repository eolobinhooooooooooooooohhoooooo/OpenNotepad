## OpenNotepad 0.1.2

A compact, full-window layout for reading and editing text.

- Removed the centered page, large headings, subtitles, and decorative button backgrounds.
- Text now fills the window, with only a 4-pixel text inset, a 32-pixel toolbar, and a 22-pixel status bar at 100% scaling.
- Uses 12-point text and compact line spacing by default. The previous default typography is migrated without changing document contents or other custom font choices.
- Removed page-width and margin settings; existing saved margins no longer restrict the text area.
- Supports smaller windows down to 480 × 320, with regression checks at three window sizes.
- Reading mode, file editing, encodings, and the offline multi-architecture installer are unchanged.

Download **OpenNotepad-Setup.exe** for the normal installation. Portable ZIPs are optional; choose the one matching your Windows architecture.

This is an unsigned prerelease. Windows SmartScreen may display a warning. Windows 10 older builds and ARM64 hardware have not yet been runtime-tested; see the repository's compatibility notes. PDF/Office documents, rendered Markdown, autosave, and tabs are not included. Large-file loading is synchronous; files over 64 MB are rejected.
