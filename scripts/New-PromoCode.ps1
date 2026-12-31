#Requires -Version 7
<#
.SYNOPSIS
    ChordLaunch のプロモーションコード (30日間フル機能) を作る。

.DESCRIPTION
    ランダムな12文字のコードと、アプリに埋め込む行を出力する。
        pwsh scripts\New-PromoCode.ps1 -LastDay 2027-03-31
    出力された行を src\license\license_key.cpp の ProductPromoCodes() の kCodes に追加し、新しい版を配布する。
    コードの平文はリポジトリに置かないこと。受付を止めるときは行を削除するか期限を短くして配布し直す。
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][datetime]$LastDay
)
$ErrorActionPreference = 'Stop'

$day = [int][Math]::Floor(($LastDay.Date - [datetime]'2020-01-01').TotalDays)
if ($day -lt 0 -or $day -gt 65535) { throw '受付期限が範囲外です。' }

# 紛らわしい I L O U を除いた32文字 (license_key.cpp の正規化と同じ)。256 は 32 で割り切れるので偏りはない
$alphabet = '0123456789ABCDEFGHJKMNPQRSTVWXYZ'
$bytes = [byte[]]::new(12)
[System.Security.Cryptography.RandomNumberGenerator]::Fill($bytes)
$code = -join ($bytes | ForEach-Object { $alphabet[$_ % 32] })

$hash = [System.Security.Cryptography.SHA256]::HashData([System.Text.Encoding]::ASCII.GetBytes($code))
$hex = [Convert]::ToHexString($hash).ToLowerInvariant()

Write-Host "コード: CL-$($code.Substring(0, 4))-$($code.Substring(4, 4))-$($code.Substring(8, 4))"
Write-Host "受付期限: $($LastDay.ToString('yyyy-MM-dd')) (日本時間)"
Write-Host "license_key.cpp の kCodes に次の行を追加してください:"
Write-Output "        { `"$hex`", $day },  // 受付期限 $($LastDay.ToString('yyyy-MM-dd'))"
