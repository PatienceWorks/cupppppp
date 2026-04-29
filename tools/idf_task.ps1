[CmdletBinding()]
param(
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$IdfArguments
)

$ErrorActionPreference = "Stop"

function Test-ReconfigureRequired {
    param(
        [string[]]$Arguments
    )

    if (-not $Arguments -or $Arguments.Count -eq 0) {
        return $true
    }

    $commandsNeedReconfigure = @(
        "build",
        "flash",
        "app",
        "app-flash",
        "bootloader",
        "bootloader-flash",
        "partition-table",
        "partition-table-flash",
        "encrypted-app-flash",
        "encrypted-flash",
        "size",
        "size-components",
        "size-files"
    )

    foreach ($argument in $Arguments) {
        if ($commandsNeedReconfigure -contains $argument) {
            return $true
        }
    }

    return $false
}

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$projectRoot = Split-Path $scriptDir -Parent

. (Join-Path $scriptDir "enter_idf_env.ps1")

if (-not $IdfArguments -or $IdfArguments.Count -eq 0) {
    $IdfArguments = @("build")
}

Push-Location $projectRoot

try {
    if (Test-ReconfigureRequired -Arguments $IdfArguments) {
        Write-Host ""
        Write-Host "Reconfiguring project with CCACHE_ENABLE=0..." -ForegroundColor Yellow
        & idf.py reconfigure "-DCCACHE_ENABLE=0"
        if ($LASTEXITCODE -ne 0) {
            exit $LASTEXITCODE
        }
    }

    Write-Host ""
    Write-Host ("Running: idf.py " + ($IdfArguments -join " ")) -ForegroundColor Cyan
    & idf.py @IdfArguments
    if ($LASTEXITCODE -ne 0) {
        exit $LASTEXITCODE
    }
}
finally {
    Pop-Location
}
