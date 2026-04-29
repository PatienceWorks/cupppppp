[CmdletBinding()]
param(
    [string]$IdfPath = "F:\esp32\Espressif\frameworks\esp-idf-v5.1.2",
    [string]$Target = "esp32s3"
)

$ErrorActionPreference = "Stop"

function Normalize-PathValue {
    param(
        [string]$PathValue,
        [string[]]$Patterns
    )

    $separator = [IO.Path]::PathSeparator
    $filteredEntries = New-Object System.Collections.Generic.List[string]

    foreach ($entry in ($PathValue -split [regex]::Escape($separator))) {
        if ([string]::IsNullOrWhiteSpace($entry)) {
            continue
        }

        $normalizedEntry = $entry.Trim()
        $shouldSkip = $false

        foreach ($pattern in $Patterns) {
            if ($normalizedEntry -like $pattern) {
                $shouldSkip = $true
                break
            }
        }

        if (-not $shouldSkip -and -not $filteredEntries.Contains($normalizedEntry)) {
            [void]$filteredEntries.Add($normalizedEntry)
        }
    }

    return ($filteredEntries -join $separator)
}

if (-not (Test-Path $IdfPath)) {
    throw "ESP-IDF 路径不存在: $IdfPath"
}

$espressifRoot = Split-Path (Split-Path $IdfPath -Parent) -Parent
$idfEnvExe = Join-Path $espressifRoot "idf-env.exe"
$idfToolsPy = Join-Path $IdfPath "tools\idf_tools.py"
$idfPyScript = Join-Path $IdfPath "tools\idf.py"

if (-not (Test-Path $idfEnvExe)) {
    throw "未找到 idf-env.exe: $idfEnvExe"
}

if (-not (Test-Path $idfToolsPy)) {
    throw "未找到 idf_tools.py: $idfToolsPy"
}

$problemPathPatterns = @(
    "*\Git\usr\bin*",
    "*/Git/usr/bin*",
    "*\tools\ccache\*",
    "*/tools/ccache/*"
)

$pythonCommand = (& $idfEnvExe config get --property python --idf-path "$IdfPath\").Trim()

if ([string]::IsNullOrWhiteSpace($pythonCommand) -or -not (Test-Path $pythonCommand)) {
    throw "未能定位 ESP-IDF Python 环境: $pythonCommand"
}

$env:PATH = Normalize-PathValue -PathValue $env:PATH -Patterns $problemPathPatterns
$env:IDF_PATH = $IdfPath
$env:IDF_TARGET = $Target
$env:CCACHE_DISABLE = "1"

$rawExports = & $pythonCommand $idfToolsPy export --format key-value

if ($LASTEXITCODE -ne 0) {
    throw "idf_tools.py export 执行失败"
}

foreach ($line in $rawExports) {
    if ([string]::IsNullOrWhiteSpace($line)) {
        continue
    }

    $separatorIndex = $line.IndexOf("=")
    if ($separatorIndex -lt 1) {
        continue
    }

    $varName = $line.Substring(0, $separatorIndex).Trim()
    $varValue = $line.Substring($separatorIndex + 1).Trim()

    if ($varName -eq "PATH") {
        $existingPath = Normalize-PathValue -PathValue $env:PATH -Patterns $problemPathPatterns
        $varValue = $varValue.Replace("%PATH%", $existingPath)
        $env:PATH = Normalize-PathValue -PathValue $varValue -Patterns $problemPathPatterns
        continue
    }

    Set-Item -Path "env:$varName" -Value $varValue
}

$env:PATH = Normalize-PathValue -PathValue $env:PATH -Patterns $problemPathPatterns
$env:IDF_TARGET = $Target
$env:IDF_CCACHE_ENABLE = "0"
$env:CCACHE_DISABLE = "1"

function global:idf.py { & $pythonCommand $idfPyScript $args }

Write-Host ""
Write-Host "Project ESP-IDF environment is ready." -ForegroundColor Green
Write-Host "IDF_PATH  : $env:IDF_PATH"
Write-Host "IDF_TARGET: $env:IDF_TARGET"
Write-Host "CCACHE    : disabled for this project session"
