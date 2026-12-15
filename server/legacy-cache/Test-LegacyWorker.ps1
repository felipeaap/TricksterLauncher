# Public read-only check. No Cloudflare credentials required.
[CmdletBinding()]
param([switch]$BeforeActivation)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$base = 'https://l.tricksterclassic.com'
function Get-PublicFile([string]$Path, [string]$Expected) {
    $res = Invoke-WebRequest -UseBasicParsing -Uri "$base/$Path" -TimeoutSec 60
    $mark = [string]$res.Headers['X-Legacy-Cache']
    Write-Host "$Path - HTTP $($res.StatusCode) - X-Legacy-Cache $mark"
    if ($res.StatusCode -ne 200) { throw "Resposta invalida em $Path" }
    if (!$BeforeActivation -and $Expected -and ($mark -cne $Expected -or
        [string]$res.Headers['Cache-Control'] -notmatch 'no-store')) {
        throw "Confira a rota do Worker para $Path. Esperado X-Legacy-Cache $Expected e Cache-Control no-store."
    }
    return $res
}
function Get-Text($response) {
    [Text.Encoding]::UTF8.GetString($response.RawContentStream.ToArray()).TrimStart([char]0xfeff)
}
$version = (Get-Text (Get-PublicFile 'version.bin' 'index')).Trim()
if ($version -cnotmatch '^[1-9][0-9]{0,9}$') { throw 'Versao invalida.' }
$xml = [xml](Get-Text (Get-PublicFile 'files.xml' 'index'))
$versions = @($xml.SelectNodes('/ArrayOfVersion/Version'))
if ($versions[-1].VersionID -ne $version) { throw 'Indices inconsistentes.' }
$hash = ($xml.SelectNodes('//Arquivo[FilePath="TrickLibClient.dll"]') | Select-Object -Last 1).FileHash
$map = (Get-Text (Get-PublicFile "legacy-cache/v$version.json" '')) | ConvertFrom-Json
if ($hash -notmatch '^[a-f0-9]{32}$' -or $map.version -ne $version -or
    $map.files.'tricklibclient.dll' -ne $hash) { throw 'Mapa divergente.' }
$path = 'patch/TrickLibClient.dll'
if ($BeforeActivation) { $path += "?h=$hash" }
$download = Get-PublicFile $path "v$version; h=$hash"
$stream = $download.RawContentStream
$stream.Position = 0
if ((Get-FileHash -InputStream $stream -Algorithm MD5).Hash -ne $hash) {
    throw 'A DLL publica diverge do files.xml.'
}
$stream.Position = 0
$sha = (Get-FileHash -InputStream $stream -Algorithm SHA256).Hash
Write-Output "OK v$version - DLL $($download.RawContentLength) bytes, SHA-256 $sha"
if ($BeforeActivation) { Write-Output 'Conferida apenas a URL com hash. As rotas do Worker ainda precisam ser validadas.' }
