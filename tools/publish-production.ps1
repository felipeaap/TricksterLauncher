<#
  Atualiza o CDN de produção do launcher novo (https://l.tricksterclassic.com/v2)
  a partir da pasta do launcher antigo (C:\www\version\patch). Rode depois de
  cada patch do jogo.

  1. No servidor: espelha patch -> v2 (robocopy /MIR; Splash.exe, manifest.json e
     maintenance.txt da v2 são preservados) e calcula o SHA-256 dos arquivos
     do manifesto, excluindo os 654 caminhos de interface auditados.
  2. Aqui: assina o manifest com a chave de produção (C:\TricksterKeys\production).
     A chave privada nunca sai desta máquina.
  3. Publica o manifest.json por último (troca atômica).

  -Launcher <exe>  publica também um Splash.exe novo (auto-atualização dos jogadores).
  -DryRun          só mostra o que mudaria, sem alterar nada no servidor.
  -LauncherOnly    (com -Launcher) publica SÓ o launcher: não espelha patch -> v2 e
                   reaproveita a lista do manifest online com as exclusoes do V2. Use quando a
                   pasta patch tem um patch de jogo que ainda não deve ir ao ar.

  -LegacyCacheOnly sincroniza apenas o mapa do Worker para o legado, sem acessar
                   a v2. A publicacao normal tambem gera o mapa automaticamente.
  -VerifyAll       confere os MD5 de todo o patch, alem da ultima versao.
#>
param(
    [string]$Launcher,
    [switch]$DryRun,
    [switch]$LauncherOnly,
    [string]$RemoteHost = $env:TRICKSTER_PUBLISH_HOST,
    [string]$User = $env:TRICKSTER_PUBLISH_USER,
    [string]$Key = $env:TRICKSTER_PUBLISH_KEY,
    [string]$PrivateKey = "C:\TricksterKeys\production\private_key.pem",
    [string]$PublicKey = "C:\TricksterKeys\production\public_key.pem",
    [string]$PublicUrl = "https://l.tricksterclassic.com/v2",
    [switch]$LegacyCacheOnly,
    [switch]$VerifyAll
)
$ErrorActionPreference = 'Stop'
if (!$RemoteHost -or !$User -or !$Key) {
    throw 'Informe -RemoteHost, -User e -Key ou defina TRICKSTER_PUBLISH_HOST, TRICKSTER_PUBLISH_USER e TRICKSTER_PUBLISH_KEY.'
}
$ssh = @('-i', $Key, '-o', 'BatchMode=yes', "$User@$RemoteHost")
$scp = @('-q', '-i', $Key, '-o', 'BatchMode=yes')
$work = Join-Path $env:TEMP "trickster-prod-publish"
New-Item -ItemType Directory -Force $work | Out-Null

function Invoke-Remote([string]$script) {
    $tmp = Join-Path $work 'step.ps1'
    Set-Content -Path $tmp -Value $script -Encoding UTF8
    & scp @scp $tmp "$User@${RemoteHost}:prod_publish_step.ps1"
    if ($LASTEXITCODE -ne 0) { throw "envio da etapa remota falhou" }
    & ssh @ssh 'powershell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File prod_publish_step.ps1'
    if ($LASTEXITCODE -ne 0) { throw "remote step failed ($LASTEXITCODE)" }
}

if ($LegacyCacheOnly -and ($LauncherOnly -or $Launcher)) {
    throw '-LegacyCacheOnly nao aceita -Launcher nem -LauncherOnly.'
}
if (!$LauncherOnly) {
    $source = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'Publish-LegacyMap.ps1'))
    $flags = if ($DryRun) { '' } else { ' -Publish' }
    if ($VerifyAll) { $flags += ' -VerifyAll' }
    Invoke-Remote ("& {" + [Environment]::NewLine + $source + [Environment]::NewLine + "}" + $flags)
    if ($LegacyCacheOnly) { return }
}

# Same exact paths for the remote inventory and local -LauncherOnly signing.
# Keep the block self-contained. It also runs in Windows PowerShell on the server.
$buildV2Exclusions = {
    $paths = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $names = @(
        'CardAlbumMobile', 'DailyCheckin', 'DailyPass', 'DrillDepthMobile',
        'LegionMobile', 'LegionSpotlight', 'MailMobile', 'MainMenuMobile',
        'MobileHud', 'OptionsMobile', 'PartyMobile', 'QuickslotSkillsHD',
        'SkillsMobile', 'WardrobeScenes'
    )
    foreach ($name in $names) {
        [void]$paths.Add("data/UI_nori/$name.nri")
    }
    # Only these 320 IDs in each layout. Gaps and future IDs stay eligible.
    $ids = @(
        1001..1012; 1101..1110; 1201..1211; 1301..1306; 1501..1506
        2001..2014; 2101..2132; 2201..2221; 2301..2316; 2501..2507; 2701..2709
        3001..3016; 3101..3112; 3201..3211; 3301..3308; 3401; 3501..3507
        4001..4013; 4101..4111; 4201..4211; 4301..4306; 4501..4506
        4701..4709; 4801..4807; 4901..4911
        5001..5017; 5019..5041; 5043; 5110; 5113; 5122; 8001..8003
    )
    foreach ($layout in 'Compact', 'Wide') {
        foreach ($id in $ids) {
            [void]$paths.Add("data/UI_nori/SkillsPanel/$layout/$id.nri")
        }
    }
    return ,$paths
}

$current = Invoke-RestMethod "$PublicUrl/manifest.json" -Headers @{ 'Cache-Control' = 'no-cache' } -TimeoutSec 30
$oldHashes = @{}; foreach ($f in $current.files) { $oldHashes[$f.FilePath] = $f.FileHash }
Write-Output "online: v$($current.version), $($current.files.Count) arquivos"

if ($LauncherOnly) {
if (-not $Launcher) { throw "-LauncherOnly exige -Launcher <exe>" }
$lhash = (Get-FileHash $Launcher -Algorithm SHA256).Hash.ToLower()
$lsize = (Get-Item $Launcher).Length
$excluded = & $buildV2Exclusions
$kept = @($current.files | Where-Object { !$excluded.Contains($_.FilePath.Replace('\','/')) })
Write-Output "so o launcher: $lhash ($lsize bytes); $($kept.Count) arquivos do v$($current.version) mantidos"
if ($lhash -eq $current.launcher.hash) { Write-Output "launcher ja publicado; manifest mantido em v$($current.version)"; return }
if ($DryRun) { Write-Output "(dry-run) nada foi publicado"; return }
$data = [pscustomobject]@{
    files = @($kept | ForEach-Object { [pscustomobject]@{ p = $_.FilePath; s = $_.FileSize; h = $_.FileHash } })
    launcher = @{ path = 'Splash.exe'; size = $lsize; hash = $lhash }
}
$hashes = Join-Path $work 'prod_hashes_launcher.json'
[IO.File]::WriteAllText($hashes, ($data | ConvertTo-Json -Depth 4 -Compress), (New-Object Text.UTF8Encoding($false)))
& scp @scp $Launcher "$User@${RemoteHost}:Splash.prod.exe"
if ($LASTEXITCODE -ne 0) { throw "envio do launcher falhou" }
Invoke-Remote @"
`$ErrorActionPreference = 'Stop'
Move-Item -Force "`$HOME\Splash.prod.exe" 'C:\www\version\v2\Splash.exe'
`$h = (Get-FileHash 'C:\www\version\v2\Splash.exe' -Algorithm SHA256).Hash.ToLower()
if (`$h -ne '$lhash') { throw "Splash.exe no servidor nao confere: `$h" }
'Splash.exe instalado na v2'
"@
$changed = @(); $removed = @(); $launcherChanged = $true
} else {
if ($Launcher) {
    if ($DryRun) { Write-Output "(dry-run) enviaria $Launcher" }
    else { & scp @scp $Launcher "$User@${RemoteHost}:Splash.prod.exe" }
}

$mirror = if ($DryRun) { '/L' } else { '' }
Invoke-Remote @"
`$ErrorActionPreference = 'Stop'
`$root = 'C:\www\version\v2'
robocopy 'C:\www\version\patch' `$root /MIR $mirror /COPY:DAT /R:2 /W:2 /NP /NJH /NDL /XF Splash.exe manifest.json maintenance.txt | Out-Null
if (`$LASTEXITCODE -ge 8) { throw "robocopy falhou (`$LASTEXITCODE)" }
if ((Test-Path "`$HOME\Splash.prod.exe") -and -not ('$mirror')) { Move-Item -Force "`$HOME\Splash.prod.exe" "`$root\Splash.exe" }
`$src = if ('$mirror') { 'C:\www\version\patch' } else { `$root }
`$base = (Resolve-Path `$src).Path.TrimEnd('\') + '\'
`$skip = @('Splash.exe', 'maintenance.txt', 'manifest.json')
`$excluded = & {
$buildV2Exclusions
}
`$omitted = 0
`$out = @(foreach (`$f in Get-ChildItem `$src -Recurse -File) {
  `$rel = `$f.FullName.Substring(`$base.Length).Replace('\','/')
  if (`$skip -contains `$rel) { continue }
  if (`$excluded.Contains(`$rel)) { `$omitted++; continue }
  [pscustomobject]@{ p = `$rel; s = `$f.Length; h = (Get-FileHash -LiteralPath `$f.FullName -Algorithm SHA256).Hash.ToLower() }
})
`$sp = Get-Item "`$root\Splash.exe"
`$json = [pscustomobject]@{ files = `$out; launcher = @{ path = 'Splash.exe'; size = `$sp.Length; hash = (Get-FileHash `$sp.FullName -Algorithm SHA256).Hash.ToLower() } } | ConvertTo-Json -Depth 4 -Compress
[IO.File]::WriteAllText("`$HOME\prod_hashes.json", `$json, (New-Object Text.UTF8Encoding(`$false)))
"hash de `$(`$out.Count) arquivos; `$omitted caminhos de interface excluidos do manifesto V2"
"@

$hashes = Join-Path $work 'prod_hashes.json'
& scp @scp "$User@${RemoteHost}:prod_hashes.json" $hashes
if ($LASTEXITCODE -ne 0) { throw 'falha ao baixar a lista filtrada de hashes do V2' }
$data = Get-Content $hashes -Raw | ConvertFrom-Json
$changed = @($data.files | Where-Object { $oldHashes[$_.p] -ne $_.h } | ForEach-Object { $_.p })
$newPaths = @{}; foreach ($f in $data.files) { $newPaths[$f.p] = 1 }
$removed = @($current.files | Where-Object { -not $newPaths.ContainsKey($_.FilePath) } | ForEach-Object { $_.FilePath })
$launcherChanged = $data.launcher.hash -ne $current.launcher.hash
Write-Output ("alterados/novos: {0}, removidos: {1}, launcher novo: {2}" -f $changed.Count, $removed.Count, $launcherChanged)
$changed | Select-Object -First 30 | ForEach-Object { "  ~ $_" }

if ($DryRun) { Write-Output "(dry-run) nada foi publicado"; return }
if ($changed.Count -eq 0 -and $removed.Count -eq 0 -and -not $launcherChanged) { Write-Output "nada mudou; manifest mantido em v$($current.version)"; return }
}

$version = [int]$current.version + 1
$manifest = Join-Path $work 'manifest.json'
& python "$PSScriptRoot\sign-hashlist.py" $hashes $PrivateKey $version $manifest
if ($LASTEXITCODE -ne 0) { throw "assinatura falhou" }

& scp @scp $manifest "$User@${RemoteHost}:manifest.prod.upload"
Invoke-Remote @"
Move-Item -Force "`$HOME\manifest.prod.upload" 'C:\www\version\v2\manifest.json'
'manifest publicado'
"@

$check = Invoke-RestMethod "$PublicUrl/manifest.json" -Headers @{ 'Cache-Control' = 'no-cache' }
Write-Output "online: v$($check.version), $($check.files.Count) arquivos"
if ($changed.Count -gt 0 -or $launcherChanged) {
    Write-Output "URLs alteradas na v2 (referencia, o launcher adiciona o hash):"
    $changed | ForEach-Object { "  $PublicUrl/$_" }
    if ($launcherChanged) { "  $PublicUrl/Splash.exe" }
}
