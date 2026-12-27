# Registers yamr in the "Open with" list for .md and .markdown files
# (current user only, no admin needed). Windows protects the *default*
# association, so after running this: right-click a .md file -> Open with
# -> yamr -> "Always".
#
# Usage:
#   .\register-open-with.ps1 [-ExePath <path\to\yamr.exe>]
#   .\register-open-with.ps1 -Unregister
param(
    [string]$ExePath,
    [switch]$Unregister
)

$ErrorActionPreference = 'Stop'
$progId = 'yamr.markdown'
$classes = 'HKCU:\Software\Classes'
$extensions = @('.md', '.markdown')

if ($Unregister) {
    if (Test-Path "$classes\$progId") {
        Remove-Item "$classes\$progId" -Recurse -Force -Confirm:$false
    }
    foreach ($ext in $extensions) {
        $openWith = "$classes\$ext\OpenWithProgids"
        if (Test-Path $openWith) {
            try { Remove-ItemProperty -Path $openWith -Name $progId -ErrorAction Stop } catch {}
        }
    }
    Write-Host 'yamr unregistered from Open with.'
    return
}

if (-not $ExePath) {
    $repoRoot = Split-Path -Parent $PSScriptRoot
    foreach ($candidate in @("$repoRoot\dist\yamr\yamr.exe", "$repoRoot\build\yamr.exe")) {
        if (Test-Path $candidate) { $ExePath = $candidate; break }
    }
}
if (-not $ExePath -or -not (Test-Path $ExePath)) {
    throw 'yamr.exe not found - pass -ExePath or build/package first.'
}
$ExePath = (Resolve-Path $ExePath).Path

New-Item -Path "$classes\$progId\shell\open\command" -Force | Out-Null
Set-ItemProperty -Path "$classes\$progId" -Name '(Default)' -Value 'Markdown Document (yamr)'
Set-ItemProperty -Path "$classes\$progId\shell\open\command" -Name '(Default)' `
    -Value "`"$ExePath`" `"%1`""
New-Item -Path "$classes\$progId\DefaultIcon" -Force | Out-Null
Set-ItemProperty -Path "$classes\$progId\DefaultIcon" -Name '(Default)' -Value "`"$ExePath`",0"

foreach ($ext in $extensions) {
    New-Item -Path "$classes\$ext\OpenWithProgids" -Force | Out-Null
    Set-ItemProperty -Path "$classes\$ext\OpenWithProgids" -Name $progId -Value ''
}

Write-Host "Registered $ExePath for 'Open with' on .md and .markdown files."
Write-Host "To make it the default: right-click a .md file -> Open with -> Choose another app -> yamr -> Always."
