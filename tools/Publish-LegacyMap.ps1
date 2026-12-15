# Windows PowerShell 5.1. Run on the patch server. No writes unless -Publish.
[CmdletBinding()]
param(
    [string]$Root = 'C:\www\version',
    [string]$Package,
    [switch]$Publish,
    [switch]$VerifyAll
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$VersionFile = Join-Path $Root 'version.bin'
$xmlFile = Join-Path $Root 'files.xml'
$replacements = @{}
if ($Package) {
    # The package publisher checks the pinned plan and the old and new SHA-256
    # hashes first. Inspect the prepared files without changing either launcher.
    $plan = [IO.File]::ReadAllText((Join-Path $Package 'release.json')) | ConvertFrom-Json
    $xmlFile = Join-Path $Package ($plan.indexes | Where-Object name -eq 'files.xml').origin
    $VersionFile = Join-Path $Package ($plan.indexes | Where-Object name -eq 'version.bin').origin
    foreach ($change in $plan.changes) {
        $replacements[$change.name.Replace('\','/')] = Join-Path $Package "cliente\$($change.name)"
    }
}
$patch = [IO.Path]::GetFullPath((Join-Path $Root 'patch')).TrimEnd('\') + '\'
$version = [IO.File]::ReadAllText($VersionFile).Trim()
if ($version -cnotmatch '^[1-9][0-9]{0,9}$') { throw 'version.bin invalido' }
$xmlHash = (Get-FileHash -LiteralPath $xmlFile -Algorithm SHA256).Hash
$doc = New-Object System.Xml.XmlDocument
$doc.XmlResolver = $null
$reader = [Xml.XmlReader]::Create($xmlFile)
try { $doc.Load($reader) } finally { $reader.Dispose() }

# files.xml is cumulative. Replace only paths mentioned by later versions.
$latest = @{}
$current = @{}
$prev = 0L
foreach ($release in $doc.SelectNodes('/ArrayOfVersion/Version')) {
    $id = [string]$release.VersionID
    if ($id -cnotmatch '^[1-9][0-9]{0,9}$' -or [long]$id -le $prev) { throw 'VersionID invalido' }
    $prev = [long]$id
    $current = @{}
    foreach ($file in $release.SelectNodes('FileList/Arquivo')) {
        $name = ([string]$file.FilePath).Replace('\','/').ToLowerInvariant()
        $hash = ([string]$file.FileHash).ToLowerInvariant()
        if (!$name -or $name -match '(^|/)(\.{0,2})(/|$)|[:\x00-\x1f]' -or
            $hash -cnotmatch '^[0-9a-f]{32}$' -or $current.ContainsKey($name)) {
            throw "Entrada invalida em files.xml v$id - $name"
        }
        $latest[$name] = $hash
        $current[$name] = $hash
    }
}
if ("$prev" -ne $version -or !$latest.Count) { throw "files.xml v$prev e version.bin v$version inconsistentes" }

# Do not publish stale keys for files removed from disk. Verify changed bytes
# before the map becomes visible. -VerifyAll is also available for the first run.
$map = @{}
foreach ($file in Get-ChildItem -LiteralPath $patch -File -Recurse -Force) {
    $name = $file.FullName.Substring($patch.Length).Replace('\','/').ToLowerInvariant()
    if (!$latest.ContainsKey($name)) { continue }
    $source = $file.FullName
    if ($replacements.ContainsKey($name)) { $source = $replacements[$name] }
    if ($VerifyAll -or $current.ContainsKey($name) -or $replacements.ContainsKey($name)) {
        if ((Get-FileHash -LiteralPath $source -Algorithm MD5).Hash -ne $latest[$name]) {
            throw "Hash legado divergente em $name"
        }
    }
    $map[$name] = $latest[$name]
}
foreach ($name in @($current.Keys) + @($replacements.Keys)) {
    if (!$map.ContainsKey($name)) { throw "Arquivo do patch ausente - $name" }
}
if (!$map.Count) { throw 'Mapa vazio' }

# Deterministic JSON, independent of the directory enumeration order.
$names = [string[]]$map.Keys
[Array]::Sort($names, [StringComparer]::Ordinal)
$sorted = [ordered]@{}
foreach ($name in $names) { $sorted[$name] = $map[$name] }
$json = [ordered]@{ version = $version; files = $sorted } | ConvertTo-Json -Compress -Depth 3
$folder = Join-Path $Root 'legacy-cache'
$target = Join-Path $folder "v$version.json"
if ([IO.File]::ReadAllText($VersionFile).Trim() -ne $version -or
    (Get-FileHash -LiteralPath $xmlFile -Algorithm SHA256).Hash -ne $xmlHash) {
    throw 'Indices alterados durante a leitura. Tente novamente.'
}
Write-Output "Legado v$version - $($map.Count) arquivos, $($current.Count) na ultima versao."
if ([IO.File]::Exists($target)) {
    if ([IO.File]::ReadAllText($target) -cne $json) {
        throw "Mapa imutavel em conflito. Gere uma nova versao do legado. $target"
    }
    Write-Output "Mapa ja conferido em $target"
    return
}
if (!$Publish) { Write-Output "Simulacao - criaria $target"; return }

[IO.Directory]::CreateDirectory($folder) | Out-Null
$temp = Join-Path $folder ([guid]::NewGuid().ToString('N') + '.tmp')
try {
    [IO.File]::WriteAllText($temp, $json, (New-Object Text.UTF8Encoding($false)))
    [IO.File]::Move($temp, $target)
} finally {
    if ([IO.File]::Exists($temp)) { [IO.File]::Delete($temp) }
}
Write-Output "Mapa publicado em $target"
