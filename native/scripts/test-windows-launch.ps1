#Requires -Version 7.2
# Launch only the supplied local player, under throwaway profiles. Probe the
# player's hidden Win32 window. The optional keyboard journey sends messages
# only to that verified hidden window. It never requests foreground focus.
[CmdletBinding()]
param(
    [string]$Executable = '.artifacts/premium/Windows/NEMESIS-PACT.exe',
    [string]$Output,
    [switch]$KeyboardJourney
)
$ErrorActionPreference = 'Stop'
$exe = (Resolve-Path -LiteralPath $Executable).Path
$info = [Diagnostics.FileVersionInfo]::GetVersionInfo($exe)
if (!$IsWindows -or $info.ProductName -cne 'NEMESIS PACT' -or $info.IsDebug) {
    throw 'Expected the NEMESIS PACT Windows Release player.'
}
if (!$Output) {
    $Output = if ($KeyboardJourney) { '.work/premium-qa/windows-controls.json' }
              else { '.work/premium-qa/windows-startup.json' }
}
$folder = [IO.Path]::GetFullPath($Output, (Get-Location).Path)
$qa = Split-Path -Parent $folder
$dir = Join-Path $qa ('sessions-' + [Guid]::NewGuid().ToString('N').Substring(0, 10))
$null = New-Item -ItemType Directory -Path $dir -Force

if (!('PactWindowProbe14' -as [type])) {
    Add-Type -TypeDefinition @"
using System;
using System.Text;
using System.Diagnostics;
using System.Runtime.InteropServices;

public static class PactWindowProbe14 {
    delegate bool Callback(IntPtr window, IntPtr context);
    [DllImport("user32")] static extern bool EnumThreadWindows(uint thread, Callback callback, IntPtr context);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint id);
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr window, StringBuilder name, int count);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern IntPtr SendMessageTimeout(
        IntPtr window, uint message, UIntPtr wparam, IntPtr lparam, uint flags, uint timeout, out UIntPtr result);
    [DllImport("user32")] static extern bool SetWindowPos(
        IntPtr window, IntPtr insertAfter, int x, int y, int width, int height, uint flags);
    [DllImport("user32")] static extern bool GetWindowRect(IntPtr window, out Rect rect);
    struct Rect { public int left, top, right, bottom; }

    public static bool Owned(IntPtr window, int id) {
        uint actual;
        var name = new StringBuilder(64);
        return GetWindowThreadProcessId(window, out actual) != 0 && actual == id &&
               !IsWindowVisible(window) && GetClassName(window, name, name.Capacity) != 0 &&
               name.ToString() == "NemesisPactVulkan";
    }
    public static IntPtr Find(Process process) {
        var window = IntPtr.Zero;
        process.Refresh();
        foreach (ProcessThread t in process.Threads) {
            EnumThreadWindows((uint)t.Id, (h, context) => {
                if (!Owned(h, process.Id)) return true;
                window = h;
                return false;
            }, IntPtr.Zero);
            if (window != IntPtr.Zero) break;
        }
        return window;
    }
    public static bool Resize(IntPtr window, int id, int w, int h) {
        // Keep position, Z-order, visibility and keyboard focus. Resize asynchronously.
        return Owned(window,id) && SetWindowPos(window, IntPtr.Zero, 0, 0, w, h, 0x4016);
    }
    public static bool SizeIs(IntPtr window, int id, int w, int h) {
        Rect rect;
        return Owned(window,id) && GetWindowRect(window,out rect) && rect.right-rect.left == w &&
               rect.bottom-rect.top == h;
    }
    public static bool Key(IntPtr window,int id, uint code) {
        UIntPtr ignored;
        return Owned(window,id) &&
            SendMessageTimeout(window,0x0100,(UIntPtr)code,IntPtr.Zero,3,1000,out ignored)!=IntPtr.Zero &&
            Owned(window,id) &&
            SendMessageTimeout(window,0x0101,(UIntPtr)code,IntPtr.Zero,3,1000,out ignored)!=IntPtr.Zero;
    }
    public static bool Close(IntPtr window,int id) {
        UIntPtr ignored;
        return Owned(window,id) &&
            SendMessageTimeout(window,0x0010,UIntPtr.Zero,IntPtr.Zero,3,1000,out ignored)!=IntPtr.Zero;
    }
    public static bool Ping(IntPtr window, int id) {
        UIntPtr result;
        return Owned(window,id) && SendMessageTimeout(window,0,UIntPtr.Zero,IntPtr.Zero,3,500,out result) != IntPtr.Zero;
    }
}
"@
}
# Retain only the process objects created by this invocation. This also
# covers a failed assertion while the independent player is still running.
$players = [Collections.Generic.List[Diagnostics.Process]]::new()
function Start-PactCheck([string]$Name, [int]$Frames) {
    $profilePath = Join-Path $dir $Name
    # Isolated, muted legacy profile. The second launch reuses the directory
    # without touching any files while the first process owns it.
    if (!(Test-Path -LiteralPath $profilePath)) {
        $null = New-Item -ItemType Directory -Path $profilePath
        $lang = if ($Name -eq 'en') { 0 } else { 1 }
        Set-Content -LiteralPath (Join-Path $profilePath 'pilot-v1.txt') -Value "$lang 0 1 1 0 1" -Encoding ascii
    }
    $arguments = @('--profile', ('"' + $profilePath + '"'), '--frames', "$Frames")
    $player = Start-Process -WindowStyle Hidden -FilePath $exe -WorkingDirectory (Split-Path -Parent $exe) -ArgumentList $arguments -PassThru
    $players.Add($player)
    $player
}
function Get-PactExit([Diagnostics.Process]$Process, [int]$Expected) {
    if (!$Process.WaitForExit(180000)) { throw "Timed out waiting for test player $($Process.Id)" }
    if ($Process.ExitCode -ne $Expected) { throw "Expected $Expected, received $($Process.ExitCode)" }
    $Process.ExitCode
}
function Invoke-PactKeys([uint32[]]$Sequence) {
    foreach ($code in $Sequence) {
        if (!$player -or $player.HasExited -or ![PactWindowProbe14]::Key($window, $player.Id, $code)) {
            throw "Test player is no longer responsive"
        }
        Start-Sleep -Milliseconds 375
    }
}

function Get-PactWindow([Diagnostics.Process]$Process) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    while (!$Process.HasExited -and $timer.ElapsedMilliseconds -lt 20000) {
        $handle = [PactWindowProbe14]::Find($Process)
        if ($handle -ne [IntPtr]::Zero) { return $handle }
        Start-Sleep -Milliseconds 25
    }
    throw 'No hidden player window'
}

function Get-PactCheckpoint([string]$Path, [int]$Phase) {
    # Only the temporary player's save file can satisfy this check.
    $header = Get-Content -LiteralPath $Path -TotalCount 2 -Encoding utf8
    if ($header[0] -notmatch '^NEMESIS-EXPEDITION-1 ' -or
        $header[1] -notmatch '^"([^"]+)" \d+ \d+ \d+ 0 0 (\d+) "([^"]*)" "([^"]*)" 0$' -or
        [int]$Matches[2] -ne $Phase -or
        [bool]$Matches[3] -ne ($Phase -ge 1) -or [bool]$Matches[4] -ne ($Phase -eq 2)) {
        throw "Unexpected checkpoint at phase $Phase"
    }
    $Matches[1]
}

function Test-PactJourney([string]$Name) {
    $down = 40
    $up = 38
    $right = 39
    $enter = 13
    $pause = 80
    $player = Start-PactCheck $Name 3600
    $window = Get-PactWindow $player
    Start-Sleep -Milliseconds 2000
    $save = Join-Path $dir "$Name/expedition-v1.sav"
    Invoke-PactKeys @($down,$enter,$down,$down,$down,$down,$enter)
    $seed = Get-PactCheckpoint $save 0
    foreach ($step in 1,2) {
        Invoke-PactKeys @($enter,$enter)
        if ((Get-PactCheckpoint $save $step) -cne $seed) { throw "Flight changed" }
    }
    $combat = (Get-FileHash -LiteralPath $save).Hash
    Invoke-PactKeys @(69,32,$pause,$up,$up,$enter)
    if ((Get-FileHash -LiteralPath $save).Hash -ne $combat) { throw "Combat checkpoint changed" }
    if (![PactWindowProbe14]::Close($window,$player.Id)) { throw 'Could not close test player' }
    $null = Get-PactExit $player 0

    $player = Start-PactCheck $Name 3600
    $window = Get-PactWindow $player
    Start-Sleep -Milliseconds 2000
    Invoke-PactKeys @($enter)
    Start-Sleep -Milliseconds 1800
    Invoke-PactKeys @($pause,$up,$enter)
    if (!(Test-Path -LiteralPath $save)) { throw "Confirmation erased the checkpoint early" }
    Invoke-PactKeys @($right,$enter)
    if ((Test-Path -LiteralPath $save) -or (Test-Path -LiteralPath (Join-Path $dir "$Name/expedition-v1.bak"))) {
        throw "Ending the temporary expedition did not remove its checkpoints"
    }
    if (![PactWindowProbe14]::Close($window,$player.Id)) { throw 'Could not close restarted test player' }
    $null = Get-PactExit $player 0
}

try {
    if ($KeyboardJourney) {
        Test-PactJourney '遠征 一'
        Test-PactJourney 'en'
        [ordered]@{
            sha256 = (Get-FileHash -LiteralPath $exe).Hash
            version = $info.ProductVersion
            hidden_window = $true
            muted_profile = $true
            input = 'local Win32 key messages'
            languages = @('ja','en')
            route_pact_combat = $true
            save_reopen_confirm_end = $true
        } | ConvertTo-Json | Tee-Object -FilePath $folder
        return
    }
    $main = Start-PactCheck '遠征 一' 600
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $handle = Get-PactWindow $main
    $conflict = Start-PactCheck '遠征 一' 10
    $denied = Get-PactExit $conflict 2
    if ($main.HasExited) { throw 'Invalid lock test' }
    $independent = Start-PactCheck en 60
    $latencies = [Collections.Generic.List[double]]::new()
    $widths = @(1280, 900, 1136)
    $heights = @(720, 690, 680)
    $resizes = 0
    $sent = $false
    $failures = 0
    while (!$main.HasExited -and $clock.ElapsedMilliseconds -lt 180000) {
        if ($resizes -lt 3 -and $latencies.Count -ge 3 + 6 * $resizes) {
            if (!$sent) {
                $sent = [PactWindowProbe14]::Resize($handle, $main.Id, $widths[$resizes], $heights[$resizes])
                if (!$sent) { throw 'Could not resize test window' }
            }
            if ([PactWindowProbe14]::SizeIs($handle, $main.Id, $widths[$resizes], $heights[$resizes])) {
                ++$resizes
                $sent = $false
            }
        }
        $timer = [Diagnostics.Stopwatch]::StartNew()
        if ([PactWindowProbe14]::Ping($handle, $main.Id)) {
            $latencies.Add($timer.Elapsed.TotalMilliseconds)
        } elseif ([PactWindowProbe14]::Owned($handle, $main.Id)) {
            ++$failures
        } else {
            break
        }
        if ($main.WaitForExit(45)) { break }
    }
    $result = Get-PactExit $main 0
    $elapsed = $clock.Elapsed.TotalSeconds
    $other = Get-PactExit $independent 0
    $reopened = Start-PactCheck '遠征 一' 60
    $released = Get-PactExit $reopened 0
    if ($latencies.Count -lt 20 -or $resizes -ne 3) { throw 'Insufficient window measurements' }
    $latencies.Sort()
    $report = [ordered]@{
        sha256 = (Get-FileHash -LiteralPath $exe).Hash
        version = $info.ProductVersion
        hidden_window = $true
        muted_profile = $true
        vulkan_driver_selection = if ($env:VK_DRIVER_FILES -or $env:VK_ICD_FILENAMES) { 'explicit' } else { 'system' }
        frames = 600
        primary_process_seconds = [math]::Round($elapsed, 3)
        primary_exit = $result
        conflict_exit = $denied
        independent_exit = $other
        reopen_exit = $released
        confirmed_resizes = $resizes
        responses = $latencies.Count
        timeouts_500ms = $failures
        response_p99_ms = [math]::Round($latencies[[int][math]::Ceiling(.99 * $latencies.Count) - 1], 3)
        response_max_ms = [math]::Round($latencies[-1], 3)
    }
    $report | ConvertTo-Json | Tee-Object -FilePath $folder
    if ($failures) { throw 'Test window failed to answer within 500 ms' }
} finally {
    foreach ($player in $players) {
        try {
            if (!$player.HasExited) {
                # No command-line search or process-name match. Close only
                # this script's own hidden, throwaway test player.
                $player.Kill()
                if (!$player.WaitForExit(15000)) {
                    Write-Warning "Timed out closing test player $($player.Id)"
                }
            }
        } catch [System.InvalidOperationException] {
            # The process exited between the state check and Kill.
        } finally {
            $player.Dispose()
        }
    }
}
