# One headless standalone Unreal session. Uses the Python bundled with UE 5.9.
[CmdletBinding()]
param(
    [string]$Editor = 'E:\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe',
    [ValidateRange(1,100000)][int]$Budget = 120,
    [ValidateRange(2,9)][int]$Repeats = 5,
    [int]$Seed = 74,
    [string]$Resume,
    [string]$Practice,
    [string]$AirCheck,
    [switch]$Build,
    [ValidateSet('17.5','13.5','Both')][string]$Motor
)

$ErrorActionPreference = 'Stop'
if ($Practice -and $Motor) { throw 'Practice uses the motor in the validated board. Omit -Motor.' }
if ($AirCheck -and ($Practice -or $Resume -or $Motor)) { throw 'AirCheck uses a validated winner.json. Omit -Motor, -Practice and -Resume.' }
if ($Resume -and $Motor -eq 'Both') { throw 'A checkpoint belongs to a single motor class. Omit -Motor or start both classes without -Resume.' }
$engine = (Get-Item -LiteralPath $Editor).Directory.Parent.Parent.FullName
$python = Join-Path $engine 'Binaries\ThirdParty\Python3\3.13\Win64\python.exe'
$project = Join-Path $PSScriptRoot 'RCRacingPractice.uproject'
$scriptFile = Join-Path $PSScriptRoot 'Scripts\optimize_racing.py'
$dll = Join-Path $PSScriptRoot 'Binaries\Win64\UnrealEditor-RCRacingPractice.dll'
$running = Get-CimInstance Win32_Process -Filter "Name LIKE 'UnrealEditor%.exe' OR Name LIKE 'RCRacingPractice%.exe'" |
    Where-Object { $_.CommandLine -like '*RCRacingPractice*' -or $_.Name -like 'RCRacingPractice*' }
if ($running) { throw 'Exit the running RCRacingPractice session before running the optimizer.' }

if ($Build -or !(Test-Path -LiteralPath $dll)) {
    $sdk = Join-Path $PSScriptRoot 'Saved\WindowsSDK'
    $previous = $env:UE_SDKS_ROOT
    try {
        if (Test-Path -LiteralPath $sdk) { $env:UE_SDKS_ROOT = $sdk }
        & (Join-Path $engine 'Build\BatchFiles\Build.bat') RCRacingPracticeEditor Win64 Development "-Project=$project" -WaitMutex -NoHotReloadFromIDE
        if ($LASTEXITCODE) { throw 'RCRacingPracticeEditor build failed.' }
    } finally {
        $env:UE_SDKS_ROOT = $previous
    }
}
$arguments = @('-B', '-u', $scriptFile, '--editor', $Editor, '--budget', $Budget, '--repeats', $Repeats, '--seed', $Seed)
if ($Resume) { $arguments += @('--resume', (Resolve-Path -LiteralPath $Resume).Path) }
if ($Practice) { $arguments += @('--practice', (Resolve-Path -LiteralPath $Practice).Path) }
if ($AirCheck) { $arguments += @('--air-check', (Resolve-Path -LiteralPath $AirCheck).Path) }
$classes = if ($Motor -eq 'Both') { @('17.5','13.5') } else { @([string]$Motor) }
$failedValidation = @()
foreach ($class in $classes) {
    $study = $arguments
    if ($class) { $study += @('--motor', $class) }
    & $python @study
    if ($LASTEXITCODE -eq 2 -and $Motor -eq 'Both') {
        $failedValidation += $class
        continue
    }
    if ($LASTEXITCODE) { throw "B74.2 search exited with code $LASTEXITCODE. See the session above." }
}
if ($failedValidation) { throw "No complete validation group for $($failedValidation -join ', ')T. See each report." }
