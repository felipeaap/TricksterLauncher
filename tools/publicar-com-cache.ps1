# Companion for combined release.json packages. Run as administrator on the server.
[CmdletBinding()]
param(
    [string]$Pacote = $PSScriptRoot,
    [switch]$Publicar
)
$ErrorActionPreference = 'Stop'
$Pacote = (Resolve-Path -LiteralPath $Pacote).Path
$publisher = Join-Path $Pacote 'publicar-tudo.ps1'
$generator = Join-Path $PSScriptRoot 'Publish-LegacyMap.ps1'

# Keep the original publisher's pinned checks, administrator gate and rollback.
& $publisher
if ($Publicar) {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = [Security.Principal.WindowsPrincipal]$identity
    if (!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        throw 'Execute como Administrador no servidor do launcher.'
    }
}
# Only version.bin activates this new map. A failed publication leaves it dormant.
& $generator -Package $Pacote -Publish:$Publicar
if ($Publicar) { & $publisher -Publicar }
