# Windows PowerShell 5.1 and PowerShell 7. No SSH, CDN or signing keys.
$ErrorActionPreference = 'Stop'
$publisher = Join-Path $PSScriptRoot '..\tools\publish-production.ps1'
$originalTemp = $env:TEMP
$sandbox = Join-Path $originalTemp ('v2-exclusions-' + [guid]::NewGuid().ToString('N'))
$allowed = @(
    'data/UI_nori/CombatMobileGlow.nri', 'data/UI_nori/CombatMobileV5.nri',
    'data/UI_nori/MobileCursor.nri', 'data/UI_nori/DailyPassDesktop.nri',
    'data/UI_nori/SkillsPanel/Wide/5018.nri', 'data/UI_nori/SkillsPanel/Compact/5042.nri',
    'data/UI_nori/SkillsPanel/Compact/8004.nri', 'data/UI_nori/SkillsPanel/Wide/1001.ucf',
    'data/UI_nori/SkillsPanel/New/1001.nri', 'data/other/SkillsMobile.nri'
)
$blocked = @(
    'data/ui_NORI/SkillsPanel/compact/1001.NRI', 'DATA\UI_nori\SkillsPanel\Wide\8003.nri',
    'data\UI_nori\LegionSpotlight.nri', 'data/UI_nori/SkillsMobile.nri'
)
function Get-TestManifest {
    $entries = foreach ($path in ($allowed + $blocked)) {
        [pscustomobject]@{ FilePath = $path; FileHash = 'test'; FileSize = 1 }
    }
    [pscustomobject]@{ version = 1; files = $entries; launcher = @{ hash = 'old' } }
}
function Stop-UnexpectedTransfer { throw 'Unexpected remote command' }
Set-Alias -Name Invoke-RestMethod -Value Get-TestManifest -Scope Script
Set-Alias -Name ssh -Value Stop-UnexpectedTransfer -Scope Script
Set-Alias -Name scp -Value Stop-UnexpectedTransfer -Scope Script

try {
    $env:TEMP = $sandbox
    # Dot-source the launcher-only dry run to exercise the installed script's
    # filter and inspect the same self-contained block sent to the patch server.
    . $publisher -LauncherOnly -Launcher $publisher -DryRun -RemoteHost 'example.invalid' -User 'test' -Key 'unused'
    if (Compare-Object $allowed @($kept.FilePath)) { throw 'Unexpected launcher-only inventory' }
    $set = & $buildV2Exclusions
    if ($set.Count -ne 654) { throw "Expected 654 paths, got $($set.Count)" }

    # Digest of the audited relative paths (lowercase, slash, ordinal sort, LF).
    $paths = [string[]]@($set | ForEach-Object { $_.ToLowerInvariant() })
    [Array]::Sort($paths, [StringComparer]::Ordinal)
    $bytes = [Text.Encoding]::UTF8.GetBytes(($paths -join [char]10))
    $sha = [Security.Cryptography.SHA256]::Create()
    try { $digest = [BitConverter]::ToString($sha.ComputeHash($bytes)).Replace('-', '') }
    finally { $sha.Dispose() }
    if ($digest -ne '67b5bd779f88b1f634dfebe4ba88c62b5748307ae3032f40386e14832119cfcb') {
        throw 'The exclusion set differs from the 654 audited paths.'
    }
    Write-Output 'OK - exact audited paths, separators, case, desktop names and new skill IDs.'
} finally {
    $env:TEMP = $originalTemp
    $dir = [IO.Path]::GetFullPath($sandbox)
    if ([IO.Path]::GetDirectoryName($dir) -eq [IO.Path]::GetFullPath($originalTemp).TrimEnd('\') -and
        [IO.Path]::GetFileName($dir) -match '^v2-exclusions-[a-f0-9]{32}$' -and
        (Test-Path -LiteralPath $dir)) {
        Remove-Item -LiteralPath $dir -Recurse -Force
    }
}
