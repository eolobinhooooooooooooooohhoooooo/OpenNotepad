param([switch]$Staged)
$ErrorActionPreference = 'Stop'

[string[]]$arguments = if ($Staged) { @('diff', '--cached', '--name-only', '--diff-filter=ACMR') } else { @('ls-files') }
$files = @(& git -c core.quotepath=false @arguments)
if ($LASTEXITCODE -ne 0 -or $files.Count -eq 0) { throw 'No Git files available to audit.' }

$allowedRoot = @('.gitignore', '.gitattributes', '.editorconfig', '.clang-format', 'CMakeLists.txt',
    'CMakePresets.json', 'README.md', 'LICENSE', 'CONTRIBUTING.md', 'SECURITY.md')
$allowedFolders = @('src', 'resources', 'tests', 'packaging', 'scripts', 'docs', '.github')
$allowedExtensions = @('.cpp', '.h', '.rc', '.ico', '.png', '.manifest', '.ps1', '.iss', '.md', '.yml', '.yaml', '.json', '.txt')
$patterns = @(
    'gh[pousr]_[A-Za-z0-9]{30,}',
    'github_pat_[A-Za-z0-9_]{40,}',
    'AKIA[0-9A-Z]{16}',
    'eyJ[A-Za-z0-9_-]{8,}\.eyJ[A-Za-z0-9_-]{8,}\.[A-Za-z0-9_-]{16,}',
    '-----BEGIN (RSA |EC |OPENSSH )?PRIVATE KEY-----',
    '(?i)[A-Z]:\\Users\\[^\\\s]+\\',
    '(?i)(password|api[_-]?key|access[_-]?token|client[_-]?secret)\s*[:=]\s*["''][A-Za-z0-9/+_=-]{12,}'
)
$blocked = @()
foreach ($file in $files) {
    $root = ($file -split '/')[0]
    if ($file -notin $allowedRoot -and $root -notin $allowedFolders) { $blocked += "$file (unapproved path)"; continue }
    if ($file -notin $allowedRoot -and [System.IO.Path]::GetExtension($file).ToLowerInvariant() -notin $allowedExtensions) {
        $blocked += "$file (unapproved file type)"; continue
    }
    if ($file -notin $allowedRoot -and [System.IO.Path]::GetExtension($file) -notin $allowedExtensions) {
        $blocked += "$file (unapproved file type)"; continue
    }
    if ($file -match '(?i)(^|/)(\.env[^/]*|credentials[^/]*|secrets[^/]*|id_rsa[^/]*|id_ed25519[^/]*)$' -or
        $file -match '(?i)\.(exe|dll|pdb|lib|obj|zip|7z|pfx|p12|pem|key|log|dmp|env)$') {
        $blocked += "$file (private or generated file)"; continue
    }
    if ($file -match '\.(png|ico)$') { continue }
    $text = if ($Staged) { (& git show ":$file") -join "`n" } else { Get-Content -LiteralPath $file -Raw }
    foreach ($pattern in $patterns) {
        if ($text -match $pattern) { $blocked += "$file (sensitive-content pattern)"; break }
    }
}
if ($blocked.Count) { throw ("Repository audit failed:`n" + ($blocked -join "`n")) }
Write-Output "Audited $($files.Count) files: no blocked paths or credential patterns found. Review the diff too."
