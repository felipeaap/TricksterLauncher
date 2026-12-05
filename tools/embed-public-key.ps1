# Writes the manifest public key into Source\NewLauncher\ProductionConfig.h.
# Usage: .\tools\embed-public-key.ps1 -PublicKey C:\TricksterKeys\production\public_key.pem
param([Parameter(Mandatory)][string]$PublicKey)
$ErrorActionPreference = 'Stop'
$header = Join-Path $PSScriptRoot '..\Source\NewLauncher\ProductionConfig.h'
$lines = (Get-Content $PublicKey) | Where-Object { $_ -ne '' }
if ($lines[0] -ne '-----BEGIN PUBLIC KEY-----') { throw 'expected a PEM public key (BEGIN PUBLIC KEY)' }
$pem = ($lines | ForEach-Object { "        `"$_\n`"" }) -join "`r`n"
$text = [IO.File]::ReadAllText($header)
$re = '(?s)(inline constexpr char PublicKeyPem\[\] =\r?\n).*?(\r?\n        ;)'
if ($text -notmatch $re) { throw 'PublicKeyPem block not found' }
$text = [regex]::Replace($text, $re, { param($m) $m.Groups[1].Value + $pem + $m.Groups[2].Value })
[IO.File]::WriteAllText($header, $text)
"embedded $PublicKey"
