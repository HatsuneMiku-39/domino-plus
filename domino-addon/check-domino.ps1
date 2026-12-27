# Checks that Domino's own files in domino\ are still exactly the finished English translation: Domino+ only adds
# files (version.dll, addons\ and themes\) and never changes one of Domino's. domino-files.sha256 has the list.
#   powershell -ExecutionPolicy Bypass -File check-domino.ps1 [Domino folder]
param([string]$Domino = (Join-Path $PSScriptRoot '..\domino'))
$Domino = (Resolve-Path -LiteralPath $Domino).Path.TrimEnd('\')
$sha = [System.Security.Cryptography.SHA256]::Create()
$known = @{}; $bad = 0
foreach ($line in [IO.File]::ReadAllLines((Join-Path $PSScriptRoot 'domino-files.sha256'))) {
    if (!$line) { continue }
    $hash, $name = $line -split '  ', 2
    $name = $name.Replace('/', '\'); $known[$name] = 1; $path = Join-Path $Domino $name
    if (!(Test-Path -LiteralPath $path)) { "missing: $name"; $bad++; continue }
    $now = [BitConverter]::ToString($sha.ComputeHash([IO.File]::ReadAllBytes($path))).Replace('-', '')
    if ($now -ne $hash) { "CHANGED: $name"; $bad++ }
}
# Ours: version.dll, addons\ and themes\. The user's: settings and backups.
Get-ChildItem -LiteralPath $Domino -Recurse -File | ForEach-Object { $_.FullName.Substring($Domino.Length + 1) } |
    Where-Object { !$known[$_] -and $_ -notmatch '^(version\.dll$|addons\\|themes\\|IniFiles\\|backup\\)' } | ForEach-Object { "not Domino's: $_"; $bad++ }
if ($bad) { "Domino's files are NOT original ($bad)."; exit 1 }
"Domino's $($known.Count) files are original."
