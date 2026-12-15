# No network, test runner or admin rights required. Windows PowerShell 5.1+.
$ErrorActionPreference = 'Stop'
$gen = Join-Path $PSScriptRoot '..\tools\Publish-LegacyMap.ps1'
$root = Join-Path ([IO.Path]::GetTempPath()) ('legacy-map-' + [guid]::NewGuid().ToString('N'))
function Assert-True($value, $label) { if (!$value) { throw $label } }
function Assert-Rejected([scriptblock]$action, [string]$expected) {
    try { & $action | Out-Null } catch {
        if ($_.Exception.Message -like "*$expected*") { return }
        throw
    }
    throw "Nao rejeitou $expected"
}
function Save-Text($relative, $text) {
    [IO.File]::WriteAllText((Join-Path $root $relative), $text)
}
function Read-Map($id) {
    [IO.File]::ReadAllText((Join-Path $root "legacy-cache\v$id.json")) | ConvertFrom-Json
}
try {
    [IO.Directory]::CreateDirectory("$root\patch\Data") | Out-Null
    [IO.Directory]::CreateDirectory("$root\stage\cliente") | Out-Null
    Save-Text 'patch\Data\A b.nri' 'untouched'
    Save-Text 'patch\example.dat' 'old'
    Save-Text 'stage\cliente\example.dat' 'new'
    $a = (Get-FileHash -LiteralPath "$root\patch\Data\A b.nri" -Algorithm MD5).Hash
    $b = (Get-FileHash -LiteralPath "$root\patch\example.dat" -Algorithm MD5).Hash
    $c = (Get-FileHash -LiteralPath "$root\stage\cliente\example.dat" -Algorithm MD5).Hash
    $v1 = "<Version><VersionID>1</VersionID><FileList>
        <Arquivo><FilePath>Data\A b.nri</FilePath><FileHash>$a</FileHash></Arquivo>
        <Arquivo><FilePath>Example.dat</FilePath><FileHash>$b</FileHash></Arquivo>
        </FileList></Version>"
    $v2 = "<Version><VersionID>2</VersionID><FileList>
        <Arquivo><FilePath>EXAMPLE.dat</FilePath><FileHash>$c</FileHash></Arquivo>
        </FileList></Version>"
    $full = "<ArrayOfVersion>$v1$v2</ArrayOfVersion>"
    Save-Text 'files.xml' "<ArrayOfVersion>$v1</ArrayOfVersion>"
    Save-Text 'version.bin' '1'
    & $gen -Root $root
    Assert-True (!(Test-Path "$root\legacy-cache")) 'Simulacao gravou arquivos'
    & $gen -Root $root -Publish -VerifyAll
    & $gen -Root $root -Publish
    $first = Read-Map 1
    Assert-True ($first.files.'data/a b.nri' -ceq $a.ToLowerInvariant()) 'Caminho normalizado'
    Assert-True ($first.files.'example.dat' -eq $b) 'MD5 inicial'

    Save-Text 'stage\release.json' '{"indexes":[{"name":"files.xml","origin":"next.xml"},{"name":"version.bin","origin":"next.bin"}],"changes":[{"name":"example.dat"}]}'
    Save-Text 'stage\next.xml' $full
    Save-Text 'stage\next.bin' '2'
    & $gen -Root $root -Package "$root\stage" -Publish
    $next = Read-Map 2
    Assert-True ($next.version -ceq '2' -and $next.files.'example.dat' -eq $c) 'MD5 do pacote'
    Assert-True ($next.files.'data/a b.nri' -eq $a) 'Preservou a chave do arquivo inalterado'
    Assert-True ([IO.File]::ReadAllText("$root\version.bin") -eq '1') 'Ativou antes da publicacao'
    Save-Text 'files.xml' $full
    Assert-Rejected { & $gen -Root $root -Publish } 'inconsistentes'
    Save-Text 'version.bin' '2'
    Assert-Rejected { & $gen -Root $root -Publish } 'divergente'
    Save-Text 'patch\example.dat' 'new'
    & $gen -Root $root -VerifyAll -Publish
    Save-Text 'files.xml' ($full.Replace($a, $b))
    Assert-Rejected { & $gen -Root $root -Publish } 'imutavel'
    Save-Text 'files.xml' ($full.Replace('EXAMPLE.dat','../Example.dat'))
    Assert-Rejected { & $gen -Root $root -Publish } 'Entrada invalida'
    Save-Text 'files.xml' ($full.Replace('EXAMPLE.dat','missing.dat'))
    Assert-Rejected { & $gen -Root $root -Publish } 'ausente'
    Write-Output 'OK - dry run, incremental, staged release, hashes, rollback, conflicts and bad input.'
} finally {
    $temp = [IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\')
    $created = [IO.Path]::GetFullPath($root)
    if ([IO.Path]::GetDirectoryName($created) -eq $temp -and
        [IO.Path]::GetFileName($created) -match '^legacy-map-[a-f0-9]{32}$') {
        Remove-Item -LiteralPath $created -Recurse -Force
    }
}
