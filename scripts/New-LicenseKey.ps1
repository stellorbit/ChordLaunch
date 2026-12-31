<#
.SYNOPSIS
    ChordLaunch のライセンスキー (買い切り) を発行する。ECDSA P-256 署名、秘密鍵はリポジトリ外に保管する。

.DESCRIPTION
    1) 鍵ペア生成 (初回のみ):
         pwsh scripts\New-LicenseKey.ps1 -NewKeyPair -PrivateKeyPath D:\secure\clp-license.key
       秘密鍵を指定パスへ保存し、src\license\license_key.cpp の ProductPublicKey() に貼る C++ 配列を表示する。
       秘密鍵は配布物・リポジトリに含めないこと。紛失すると新規キーを発行できず、流出すると偽造される。

    2) キー発行:
         pwsh scripts\New-LicenseKey.ps1 -PrivateKeyPath D:\secure\clp-license.key -Serial 1001
       119 文字のキーを 5 文字ごとのハイフン区切りで表示する。シリアルは一意にし、失効が必要なものは
       license_key.cpp の RevokedSerials() に追加して更新版で配布する。
#>
[CmdletBinding()]
param(
    [switch]$NewKeyPair,
    [Parameter(Mandatory = $true)][string]$PrivateKeyPath,
    [uint32]$Serial = 0,
    [datetime]$IssuedDate = (Get-Date)
)
$ErrorActionPreference = 'Stop'

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$fullKeyPath = [System.IO.Path]::GetFullPath($PrivateKeyPath)
if ($fullKeyPath.StartsWith($repoRoot, [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "秘密鍵をリポジトリ内 ($repoRoot) に置くことはできません。別の場所を指定してください。"
}

function ConvertTo-Base32 {
    param([byte[]]$Bytes)
    $alphabet = '0123456789ABCDEFGHJKMNPQRSTVWXYZ'
    $sb = New-Object System.Text.StringBuilder
    $buffer = 0; $bits = 0
    foreach ($b in $Bytes) {
        $buffer = (($buffer -shl 8) -bor $b) -band 0xFFFFFF
        $bits += 8
        while ($bits -ge 5) {
            [void]$sb.Append($alphabet[($buffer -shr ($bits - 5)) -band 31])
            $bits -= 5
        }
        $buffer = $buffer -band ((1 -shl $bits) - 1)
    }
    if ($bits -gt 0) { [void]$sb.Append($alphabet[($buffer -shl (5 - $bits)) -band 31]) }
    return $sb.ToString()
}

if ($NewKeyPair) {
    if (Test-Path -LiteralPath $fullKeyPath) { throw "既に存在します (上書きしません): $fullKeyPath" }
    $ecdsa = [System.Security.Cryptography.ECDsa]::Create([System.Security.Cryptography.ECCurve]::CreateFromFriendlyName('nistP256'))
    $dir = Split-Path -Parent $fullKeyPath
    if ($dir -and -not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Path $dir | Out-Null }
    [System.IO.File]::WriteAllText($fullKeyPath, [Convert]::ToBase64String($ecdsa.ExportPkcs8PrivateKey()))
    $q = $ecdsa.ExportParameters($false).Q
    $fmt = { param([byte[]]$a) ($a | ForEach-Object { '0x{0:X2}' -f $_ }) -join ', ' }
    Write-Host "秘密鍵を保存しました: $fullKeyPath"
    Write-Host "license_key.cpp の ProductPublicKey() を次の内容に置き換えてください:"
    Write-Host "    static const PublicKey kKey{"
    Write-Host "        { $(& $fmt $q.X) },"
    Write-Host "        { $(& $fmt $q.Y) }"
    Write-Host "    };"
    return
}

if ($Serial -eq 0) { throw '-Serial に 1 以上の値を指定してください。' }
if (-not (Test-Path -LiteralPath $fullKeyPath)) { throw "秘密鍵が見つかりません: $fullKeyPath" }
$ecdsa = [System.Security.Cryptography.ECDsa]::Create()
$ecdsa.ImportPkcs8PrivateKey([Convert]::FromBase64String([System.IO.File]::ReadAllText($fullKeyPath).Trim()), [ref]$null)

$day = [int][Math]::Floor(($IssuedDate.Date - [datetime]'2020-01-01').TotalDays)
if ($day -lt 0 -or $day -gt 65535) { throw '発行日が範囲外です。' }
$payload = [byte[]]@(
    0x43, 0x4C, 1, 1,
    (($Serial -shr 24) -band 0xFF), (($Serial -shr 16) -band 0xFF), (($Serial -shr 8) -band 0xFF), ($Serial -band 0xFF),
    (($day -shr 8) -band 0xFF), ($day -band 0xFF)
)
$sig = $ecdsa.SignData($payload, [System.Security.Cryptography.HashAlgorithmName]::SHA256,
    [System.Security.Cryptography.DSASignatureFormat]::IeeeP1363FixedFieldConcatenation)
$key = ConvertTo-Base32 ($payload + $sig)
$grouped = ($key -split '(.{5})' | Where-Object { $_ }) -join '-'
Write-Host "シリアル: $Serial  発行日: $($IssuedDate.ToString('yyyy-MM-dd'))"
Write-Output $grouped
