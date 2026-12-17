if (-not $env:IDF_PATH -or -not (Test-Path "$env:IDF_PATH\export.ps1")) {
    $candidates = @()
    if (Test-Path "C:\Espressif\frameworks") {
        $candidates += Get-ChildItem "C:\Espressif\frameworks" -Directory -Filter "esp-idf*" | ForEach-Object { $_.FullName }
    }
    $candidates += @(
        "C:\Espressif\esp-idf",
        "D:\Espressif\esp-idf",
        "$HOME\esp\esp-idf"
    )
    $found = $candidates | Where-Object { Test-Path "$_\export.ps1" } | Select-Object -First 1
    if (-not $found) {
        Write-Error "ESP-IDF not found. Set IDF_PATH or install ESP-IDF v5.1+ before running this script."
        exit 1
    }
    $env:IDF_PATH = $found
}

if (-not $env:IDF_TOOLS_PATH) {
    $espParent = Split-Path $env:IDF_PATH -Parent
    $espGrand = Split-Path $espParent -Parent
    if (Test-Path "$espParent\tools\python_env") {
        $env:IDF_TOOLS_PATH = "$espParent\tools"
    } elseif ($espGrand -and (Test-Path "$espGrand\tools\python_env")) {
        $env:IDF_TOOLS_PATH = "$espGrand\tools"
    } elseif (Test-Path "C:\Espressif\tools\python_env") {
        $env:IDF_TOOLS_PATH = "C:\Espressif\tools"
    } elseif (Test-Path "$HOME\.espressif") {
        $env:IDF_TOOLS_PATH = "$HOME\.espressif"
    }
}

. "$env:IDF_PATH\export.ps1"
