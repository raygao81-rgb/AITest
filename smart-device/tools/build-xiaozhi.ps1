# Build the xiaozhi firmware (with the mini apps) and optionally flash it.
#   .\tools\build-xiaozhi.ps1            build only
#   .\tools\build-xiaozhi.ps1 -Flash     build, then write the app partition only (keeps nvs + assets)
#   .\tools\build-xiaozhi.ps1 -Flash -Full   also write bootloader / partition table / otadata
#   .\tools\build-xiaozhi.ps1 -Reconfigure    re-run cmake configure first (needed after Kconfig edits)
param(
    [switch]$Flash,
    [switch]$Full,
    [switch]$Reconfigure,
    [int]$Port = 3
)
$env:IDF_TOOLS_PATH = "D:\esp"
$env:PATH = "D:\esp\python_env\idf6.1_py3.13_env\Scripts;" + $env:PATH
. D:\esp\v6.1\esp-idf\export.ps1 | Out-Null
$proj = Join-Path (Split-Path $PSScriptRoot -Parent) "xiaozhi"
Set-Location $proj
New-Item -ItemType Directory -Force build | Out-Null
# sdkconfig.apps-amoled-2.16 = board / language choices identical to the official release build.
# A fresh tree needs -Reconfigure once (creates sdkconfig and downloads managed_components).
if ($Reconfigure -or -not (Test-Path sdkconfig)) {
    idf.py -DIDF_TARGET=esp32s3 "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.apps-amoled-2.16" reconfigure *> build\configure.log
    if ($LASTEXITCODE -ne 0) {
        Get-Content build\configure.log | Select-String -Pattern "error|Error" | Select-Object -First 20
        exit 1
    }
}
idf.py build *> build\build-latest.log
$code = $LASTEXITCODE
Get-Content build\build-latest.log |
    Select-String -Pattern "error:|FAILED:|Project build complete|binary size|warning:.*apps[/\\]" |
    ForEach-Object { $_.Line.Substring(0, [Math]::Min(220, $_.Line.Length)) } | Select-Object -First 40
if ($code -ne 0) { exit $code }
if ($Flash) {
    if ($Full) {
        esptool.py -p "COM$Port" -b 921600 write-flash 0x0 build/bootloader/bootloader.bin 0x8000 build/partition_table/partition-table.bin 0xd000 build/ota_data_initial.bin 0x20000 build/xiaozhi.bin
    } else {
        esptool.py -p "COM$Port" -b 921600 write-flash 0x20000 build/xiaozhi.bin
    }
}
