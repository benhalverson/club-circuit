# Requires a built RCRacingPracticeEditor target. All render settings are per launch.
[CmdletBinding()]
param(
    [string]$Editor = 'E:\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe',
    [switch]$ProjectQuality,
    [switch]$Benchmark
)

$ErrorActionPreference = 'Stop'
if (!(Test-Path -LiteralPath $Editor -PathType Leaf)) {
    throw 'Pass -Editor with the full path to UnrealEditor.exe for UE 5.9.'
}
$project = Join-Path $PSScriptRoot 'RCRacingPractice.uproject'
$launch = @(
    ('"{0}"' -f $project), '/Game/ClubCircuit/Lvl_B74_NorCal_Test',
    '-game', '-NoSplash', '-NoLiveCoding', '-NoP4', '-Windowed',
    '-ResX=2560', '-ResY=1440', '-ForceRes', '-NoVSync'
)
$commands = @('t.MaxFPS 0', 'r.VSync 0', 'r.ScreenPercentage 100', 'r.DynamicRes.OperationMode 0')
if (!$ProjectQuality) {
    $launch += '-noraytracing'
    $commands += @('r.AntiAliasingMethod 2', 'r.MotionBlurQuality 0',
                   'r.ReflectionMethod 2', 'r.SSR.Quality 2')
}
if ($Benchmark) {
    $log = Join-Path $PSScriptRoot 'Saved\B74Profile.log'
    $launch += @('-B74StandaloneTest', '-NoSound', '-Unattended', '-RenderOffscreen', ('-abslog="{0}"' -f $log))
    $commands += 'ClubCircuit.B74.Profile'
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
