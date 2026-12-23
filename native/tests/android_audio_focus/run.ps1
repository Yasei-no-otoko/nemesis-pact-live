[CmdletBinding()]
param([string]$JavaHome)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../../..')).Path
$production = Join-Path $root 'native/android/app/src/main/java/net/nemesispact/nativegame/PactAudioFocus.java'
$entry = Join-Path $PSScriptRoot 'PactAudioFocusTest.java'
$stubs = Join-Path $PSScriptRoot 'stubs'
$work = Join-Path $root '.work/premium-qa/audio-focus'
$classes = Join-Path $work 'classes'

if (!$JavaHome) {
    $candidates = @($env:JAVA_HOME)
    $compiler = Get-Command javac.exe -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($compiler) { $candidates += Split-Path (Split-Path $compiler.Source) }
    $candidates += @(Get-Item -Path "$env:ProgramFiles/Unity/Hub/Editor/*/Editor/Data/PlaybackEngines/AndroidPlayer/OpenJDK" -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | Select-Object -ExpandProperty FullName)
    $JavaHome = $candidates | Where-Object { $_ -and (Test-Path -LiteralPath "$_/bin/javac.exe") } |
        Select-Object -First 1
}
if (!$JavaHome -or !(Test-Path -LiteralPath "$JavaHome/bin/javac.exe") -or
    !(Test-Path -LiteralPath "$JavaHome/bin/java.exe")) {
    throw 'Specify -JavaHome with a local JDK 17 or later.'
}

New-Item -ItemType Directory -Force -Path $classes | Out-Null
$files = @(Get-ChildItem -Path $stubs -File -Recurse -Filter '*.java' | Select-Object -ExpandProperty FullName)
$files += @($production, $entry)
Write-Output "Production class SHA-256 $((Get-FileHash -Algorithm SHA256 -LiteralPath $production).Hash)"
Push-Location -LiteralPath $work
try {
    & "$JavaHome/bin/javac.exe" '-J-Xms8m' '-J-Xmx64m' '-J-XX:+UseSerialGC' '-J-XX:-UsePerfData' '-version'
    if ($LASTEXITCODE) { throw 'Could not start javac' }
    $compile = @('-J-Xms8m', '-J-Xmx64m', '-J-XX:+UseSerialGC', '-J-XX:-UsePerfData',
        "-J-Djava.io.tmpdir=$work", '-proc:none', '--release', '8', '-encoding', 'UTF-8',
        '-Xlint:all,-options', '-Werror', '-classpath', $stubs, '-sourcepath', $stubs, '-d', $classes)
    & "$JavaHome/bin/javac.exe" @compile @files
    if ($LASTEXITCODE) { throw "Audio focus Java compilation failed ($LASTEXITCODE)" }
    & "$JavaHome/bin/java.exe" '-Xms8m' '-Xmx48m' '-XX:+UseSerialGC' '-XX:-UsePerfData' "-Djava.io.tmpdir=$work" -classpath $classes net.nemesispact.nativegame.PactAudioFocusTest
    if ($LASTEXITCODE) { throw "Audio focus regression failed ($LASTEXITCODE)" }
} finally {
    Pop-Location
}
