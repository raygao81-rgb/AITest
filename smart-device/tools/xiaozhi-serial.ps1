# Talk to the xiaozhi board over its USB Serial/JTAG port (COM3).
# Opens the port without touching DTR/RTS so the board does not reset, prints everything it
# sends for -Seconds, optionally sending the lines in -Commands first (one per -Gap ms).
# Optional -Reset performs the esptool-style reset sequence before reading.
param(
    [int]$Seconds = 10,
    [string[]]$Commands = @(),
    [int]$Gap = 1500,
    [int]$Port = 3,
    [switch]$Reset,
    [string]$ShotFile = ""
)
$p = New-Object System.IO.Ports.SerialPort "COM$Port", 115200, None, 8, One
$p.ReadTimeout = 200
$p.ReadBufferSize = 1MB
$p.NewLine = "`n"
$opened = $false
for ($i = 0; $i -lt 20 -and -not $opened; $i++) {
    try { $p.Open(); $opened = $true } catch { Start-Sleep -Milliseconds 500 }
}
if (-not $opened) { throw "cannot open COM$Port (busy, missing or board re-enumerating)" }
if ($Reset) {
    $p.DtrEnable = $false; $p.RtsEnable = $true; Start-Sleep -Milliseconds 200
    $p.DtrEnable = $true; $p.RtsEnable = $false; Start-Sleep -Milliseconds 200
    $p.DtrEnable = $false; $p.RtsEnable = $false
}
$sb = New-Object System.Text.StringBuilder
function Pump([int]$ms) {
    $end = (Get-Date).AddMilliseconds($ms)
    while ((Get-Date) -lt $end) {
        try { [void]$sb.Append($p.ReadExisting()) } catch {}
        Start-Sleep -Milliseconds 10
    }
}
foreach ($c in $Commands) {
    Pump 300
    [void]$sb.Append("`n>>> $c`n")
    $p.Write("$c`n")
    Pump $Gap
}
Pump ($Seconds * 1000)
$p.Close()
$text = $sb.ToString() -replace "`r", ""
# A `shot` command prints a JPEG base64-encoded between [SHOT] begin/end; save it when asked.
if ($ShotFile -ne "") {
    $ShotFile = [IO.Path]::GetFullPath($PSScriptRoot + "\..\" + $ShotFile)
    $b64 = ($text -split "`n" | Where-Object { $_.StartsWith("[SHOT] ") -and $_ -notmatch "begin|end|failed" } |
        ForEach-Object { $_.Substring(7).Trim() }) -join ""
    $text = ($text -split "`n" | Where-Object { -not $_.StartsWith("[SHOT] ") }) -join "`n"
    if ($b64.Length -gt 0) {
        [IO.File]::WriteAllBytes($ShotFile, [Convert]::FromBase64String($b64))
        $text += "[SHOT] saved $($b64.Length) base64 chars -> $ShotFile"
    } else {
        $text += "[SHOT] no data found"
    }
}
$text
