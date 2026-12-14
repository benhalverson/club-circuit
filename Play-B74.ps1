# Requires a built RCRacingPracticeEditor target. All render settings are per launch.
[CmdletBinding()]
param(
    [string]$Editor = 'E:\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe',
    [switch]$ProjectQuality,
    [switch]$NorCal,
    [switch]$Flysky,
    [switch]$Benchmark
)

$ErrorActionPreference = 'Stop'
if (!(Test-Path -LiteralPath $Editor -PathType Leaf)) {
    throw 'Pass -Editor with the full path to UnrealEditor.exe for UE 5.9.'
}
$project = Join-Path $PSScriptRoot 'RCRacingPractice.uproject'
$level = if ($NorCal -or $Benchmark -or $Flysky) { 'Lvl_B74_NorCal_Test' } else { 'Lvl_Carpet_Editor' }
$launch = @(
    ('"{0}"' -f $project), "/Game/ClubCircuit/$level",
    '-game', '-NoSplash', '-NoLiveCoding', '-NoP4', '-Windowed', '-NoVSync'
)
if ($Flysky) { $launch += '-FlyskySetup' }
$commands = @('t.MaxFPS 0', 'r.VSync 0', 'r.ScreenPercentage 100', 'r.DynamicRes.OperationMode 0')
if (!$ProjectQuality) {
    $launch += '-noraytracing'
    $commands += @('r.AntiAliasingMethod 2', 'r.MotionBlurQuality 0',
                   'r.ReflectionMethod 2', 'r.SSR.Quality 2')
}
if ($Benchmark) {
    $log = Join-Path $PSScriptRoot 'Saved\B74Profile.log'
    $launch += @('-ResX=2560', '-ResY=1440', '-ForceRes')
    $launch += @('-B74StandaloneTest', '-NoSound', '-Unattended', '-RenderOffscreen', ('-abslog="{0}"' -f $log))
    $commands += 'ClubCircuit.B74.Profile'
} else {
    # Use the scaled work area, excluding the taskbar. Leave room for the frame
    # and title bar, then let Unreal center the window on the primary monitor.
    Add-Type -AssemblyName System.Windows.Forms
    $area = [System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea
    $scale = [Math]::Min(1.0, [Math]::Min(($area.Width - 32) / 1600, ($area.Height - 80) / 900))
    $units = [Math]::Floor(100 * $scale)
    $launch += @("-ResX=$(16 * $units)", "-ResY=$(9 * $units)")
}
$launch += ('-ExecCmds="{0}"' -f ($commands -join ','))
if ($Benchmark) {
    $process = Start-Process -FilePath $Editor -ArgumentList $launch -WindowStyle Hidden -PassThru -Wait
    $results = Select-String -LiteralPath $log -Pattern 'LogTemp: .*B74 PROFILE'
    $results.Line
    if ($process.ExitCode -ne 0 -or !($results.Line -match 'B74 PROFILE COMPLETE')) {
        throw "B74 benchmark failed. See $log"
    }
} else {
    Start-Process -FilePath $Editor -ArgumentList $launch
}
