$langList = Get-WinUserLanguageList
$zhTW = $langList | Where-Object LanguageTag -eq "zh-Hant-TW"
if (-not $zhTW) {
    $zhTW = New-WinUserLanguageList "zh-Hant-TW"
    $langList += $zhTW
}
$tip = "0404:{8C9D652A-9B99-4B77-BA9A-3B0F76923B7B}{A3668853-2ED4-4D4B-A951-DE1C8B4C0A29}"
if ($zhTW.InputMethodTips -notcontains $tip) {
    $zhTW.InputMethodTips.Add($tip)
    Set-WinUserLanguageList $langList -Force
    Write-Host "Added Win-McBopomofo to language list."
} else {
    Write-Host "Win-McBopomofo already in language list."
}
