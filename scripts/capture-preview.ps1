param(
    [Parameter(Mandatory = $true)][int]$ProcessId,
    [string]$OutputPath = ''
)
$ErrorActionPreference = 'Stop'
if (!$OutputPath) { $OutputPath = Join-Path $PSScriptRoot '..\docs\images\preview.png' }
$OutputPath = [System.IO.Path]::GetFullPath($OutputPath)
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class PreviewWindow {
    [StructLayout(LayoutKind.Sequential)]
    public struct Rect { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr window, out Rect rect);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr window, IntPtr dc, uint flags);
    [DllImport("dwmapi.dll")] public static extern int DwmGetWindowAttribute(IntPtr window, int attribute, out Rect rect, int size);
}
'@
$process = Get-Process -Id $ProcessId
if ($process.ProcessName -ne 'OpenNotepad') { throw 'Only an OpenNotepad window may be captured.' }
$window = $process.MainWindowHandle
if ($window -eq [IntPtr]::Zero) { throw 'The app has no visible window.' }
$rect = New-Object PreviewWindow+Rect
[void][PreviewWindow]::GetWindowRect($window, [ref]$rect)
$bitmap = New-Object System.Drawing.Bitmap(($rect.Right - $rect.Left), ($rect.Bottom - $rect.Top))
$graphics = [System.Drawing.Graphics]::FromImage($bitmap)
$dc = $graphics.GetHdc()
try {
    if (![PreviewWindow]::PrintWindow($window, $dc, 2)) { throw 'Window-only capture failed. Desktop capture is intentionally disabled.' }
} finally {
    $graphics.ReleaseHdc($dc)
    $graphics.Dispose()
}
$frame = New-Object PreviewWindow+Rect
$crop = $null
try {
    $result = [PreviewWindow]::DwmGetWindowAttribute($window, 9, [ref]$frame, 16)
    if ($result -eq 0) {
        $bounds = New-Object System.Drawing.Rectangle(($frame.Left - $rect.Left), ($frame.Top - $rect.Top), ($frame.Right - $frame.Left), ($frame.Bottom - $frame.Top))
        $crop = $bitmap.Clone($bounds, $bitmap.PixelFormat)
    }
    $image = if ($crop) { $crop } else { $bitmap }
    [void][System.IO.Directory]::CreateDirectory([System.IO.Path]::GetDirectoryName([System.IO.Path]::GetFullPath($OutputPath)))
    $image.Save([System.IO.Path]::GetFullPath($OutputPath), [System.Drawing.Imaging.ImageFormat]::Png)
} finally {
    if ($crop) { $crop.Dispose() }
    $bitmap.Dispose()
}
Write-Output "Captured only the OpenNotepad window. Review $OutputPath before publishing."
