[CmdletBinding()]
param(
    [string]$OutputDirectory,
    [switch]$Offline,
    [switch]$IncludeXR,
    [switch]$SignRelease,
    [switch]$Lint,
    [string]$BundletoolJar = $env:BUNDLETOOL_JAR,
    [switch]$XrOnly,
    [string]$PreviousXrApk,
    [string]$XrDebugKeystore
)
$ErrorActionPreference = 'Stop'
$nativeRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$projectRoot = Split-Path $nativeRoot
if ($XrOnly -and ($SignRelease -or $IncludeXR)) { throw 'Use -XrOnly by itself for a local headset build.' }
$withXr = $XrOnly -or $IncludeXR
if (($PreviousXrApk -or $XrDebugKeystore) -and !$withXr) { throw 'Select -XrOnly or -IncludeXR.' }
if ($PreviousXrApk) { $PreviousXrApk = (Resolve-Path -LiteralPath $PreviousXrApk).Path }
if (!$OutputDirectory) {
    $folder = if ($XrOnly) { 'AndroidXR' } else { 'Android' }
    $OutputDirectory = Join-Path $projectRoot ".artifacts/premium/$folder"
}
$OutputDirectory = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
$android = Join-Path $nativeRoot 'android'
$work = Join-Path $projectRoot '.work/native-android'
$testKey = Join-Path $work 'test-only.p12'
# Preserve the developer identity used by the original AURA builds. Only
# androiddebugkey with standard test credentials is used for XR. Never export it.
$xrKey = $testKey
if ($withXr) {
    $debugHome = if ($env:ANDROID_USER_HOME) { $env:ANDROID_USER_HOME } else { Join-Path $HOME '.android' }
    $defaultXrKey = Join-Path $debugHome 'debug.keystore'
    if ($XrDebugKeystore) { $xrKey = (Resolve-Path -LiteralPath $XrDebugKeystore).Path }
    elseif (($XrOnly -or $PreviousXrApk) -and (Test-Path -LiteralPath $defaultXrKey -PathType Leaf)) { $xrKey = $defaultXrKey }
}
$outputs = Join-Path $android 'app/build/outputs'
$javaBefore = $env:JAVA_HOME
$sdkBefore = $env:ANDROID_HOME

try {
    # Unity ships both tools. Prefer explicitly configured standalone installations.
    $unity = Get-ChildItem -Path "$env:ProgramFiles/Unity/Hub/Editor/*/Editor/Data/PlaybackEngines/AndroidPlayer" -Directory -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending
    if (!$env:JAVA_HOME -or !(Test-Path -LiteralPath "$env:JAVA_HOME/bin/java.exe")) {
        $jdk = @("$env:ProgramFiles/Android/Android Studio/jbr") +
            @($unity | ForEach-Object { Join-Path $_.FullName 'OpenJDK' })
        $env:JAVA_HOME = $jdk | Where-Object { Test-Path -LiteralPath "$_/bin/javac.exe" } | Select-Object -First 1
    }
    if (!$env:JAVA_HOME) { throw 'Set JAVA_HOME to a JDK 17 or 21 installation.' }
    if (!$env:ANDROID_HOME) { $env:ANDROID_HOME = $env:ANDROID_SDK_ROOT }
    if (!$env:ANDROID_HOME) { $env:ANDROID_HOME = Join-Path $env:LOCALAPPDATA 'Android/Sdk' }
    $buildTools = Join-Path $env:ANDROID_HOME 'build-tools/36.0.0'
    if (!(Test-Path -LiteralPath "$buildTools/aapt2.exe")) { throw 'Install Android SDK Build Tools 36.0.0 and check ANDROID_HOME.' }
    if (!$BundletoolJar) {
        $BundletoolJar = $unity | ForEach-Object {
            Get-ChildItem -Path "$($_.FullName)/Tools/bundletool-all-*.jar" -File -ErrorAction SilentlyContinue
        } | Select-Object -First 1 -ExpandProperty FullName
    }
    if (!$BundletoolJar -or !(Test-Path -LiteralPath $BundletoolJar -PathType Leaf)) {
        throw 'Supply -BundletoolJar or BUNDLETOOL_JAR with a local bundletool-all JAR.'
    }
    $BundletoolJar = (Resolve-Path -LiteralPath $BundletoolJar).Path
    $java = Join-Path $env:JAVA_HOME 'bin/java.exe'
    $python = (Get-Command python.exe -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source
    $variant = if ($XrOnly) { 'xr' } else { 'flat' }
    $taskName = if ($XrOnly) { 'Xr' } else { 'Flat' }
    $tasks = @(":app:assemble${taskName}Release", ":app:bundle${taskName}Release", '--console', 'plain',
               '--max-workers=3', '--no-daemon', '--no-configuration-cache')
    if ($Offline) { $tasks += '--offline' }
    if ($Lint) {
        $tasks += ":app:lint${taskName}Release"
        if ($withXr) { $tasks += ':app:lintXrDebug' }
    }
    # Override any user-level Gradle property even on an unsigned build.
    $tasks += if ($SignRelease) { '-PpactSignRelease=true' } else { '-PpactSignRelease=false' }
    if ($withXr) { $tasks += @(':app:assembleXrDebug', "-PpactTestKeystore=$xrKey") }
    New-Item -ItemType Directory -Force -Path $work | Out-Null
    $needsTestKey = (!$SignRelease -and !$XrOnly) -or ($withXr -and $xrKey -eq $testKey)
    if ($needsTestKey -and !(Test-Path -LiteralPath $testKey)) {
        # Public test credentials, never used by the release signing configuration.
        & "$env:JAVA_HOME/bin/keytool.exe" -genkeypair -keystore $testKey -storetype PKCS12 -alias androiddebugkey `
            -dname 'CN=Android Debug,O=Nemesis Pact Local Test,C=JP' -keyalg RSA -keysize 2048 `
            -validity 10000 -storepass android -keypass android -noprompt
        if ($LASTEXITCODE) { throw "Test signing key creation failed ($LASTEXITCODE)" }
    }

    & (Join-Path $android 'gradlew.bat') -p $android @tasks
    if ($LASTEXITCODE) { throw "Android build failed ($LASTEXITCODE)" }

    $suffix = if ($SignRelease) { 'signed' } else { 'unsigned' }
    $apkName = if ($SignRelease) { 'app-flat-release.apk' } else { "app-$variant-release-unsigned.apk" }
    $bundle = Join-Path $outputs "bundle/${variant}Release/app-$variant-release.aab"
    $files = @{
        "NEMESIS-PACT-$variant-release-$suffix.aab" = $bundle
        "NEMESIS-PACT-$variant-release-$suffix.apk" = Join-Path $outputs "apk/$variant/release/$apkName"
    }
    if (!$SignRelease) {
        # Exercise the bundle-to-APK path, not a separate debug game binary.
        $archive = Join-Path $work "$variant-test.apks"
        $localKey = if ($XrOnly) { $xrKey } else { $testKey }
        $localName = if ($XrOnly) { 'NEMESIS-PACT-xr-release-test.apk' } else { 'NEMESIS-PACT-flat.apk' }
        & $java -jar $BundletoolJar build-apks "--bundle=$bundle" "--output=$archive" --overwrite `
            --mode=universal "--aapt2=$buildTools/aapt2.exe" "--ks=$localKey" --ks-key-alias=androiddebugkey `
            --ks-pass=pass:android --key-pass=pass:android
        if ($LASTEXITCODE) { throw "Test APK generation failed ($LASTEXITCODE)" }
        $files[$localName] = Join-Path $work "$variant-test.apk"
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $zip = [System.IO.Compression.ZipFile]::OpenRead($archive)
        try {
            [System.IO.Compression.ZipFileExtensions]::ExtractToFile(
                $zip.GetEntry('universal.apk'), $files[$localName], $true)
        } finally { $zip.Dispose() }
        # bundletool uses the ZIP epoch for deterministic entries.
        [System.IO.File]::SetLastWriteTimeUtc($files[$localName],
            [System.IO.File]::GetLastWriteTimeUtc($bundle))
    }
    if ($withXr) {
        $files['NEMESIS-PACT-xr.apk'] = Join-Path $outputs 'apk/xr/debug/app-xr-debug.apk'
    }
    $report = if ($XrOnly) { 'xr' } else { $suffix }
    $staging = Join-Path $work $report
    New-Item -ItemType Directory -Force -Path $staging | Out-Null
    foreach ($name in $files.Keys) {
        Copy-Item -LiteralPath $files[$name] -Destination (Join-Path $staging $name) -Force
    }
    $checks = @($staging, '--bundletool', $BundletoolJar)
    if ($SignRelease) { $checks += '--signed' }
    if ($IncludeXR) { $checks += '--xr' }
    if ($XrOnly) { $checks += '--xr-only' }
    if ($PreviousXrApk) { $checks += @('--previous-xr-apk', $PreviousXrApk) }
    & $python (Join-Path $PSScriptRoot 'verify-android.py') @checks
    if ($LASTEXITCODE) { throw "Android package checks failed ($LASTEXITCODE)" }
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    foreach ($name in @($files.Keys) + @("android-$report-verification.json")) {
        Copy-Item -LiteralPath (Join-Path $staging $name) -Destination (Join-Path $OutputDirectory $name) -Force
        Get-Item -LiteralPath (Join-Path $OutputDirectory $name)
    }
} finally {
    $env:JAVA_HOME = $javaBefore
    $env:ANDROID_HOME = $sdkBefore
}
