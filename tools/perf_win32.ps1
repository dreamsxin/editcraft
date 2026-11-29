# WP-19 Win32 baseline. Run from an interactive Windows desktop after building
# the requested configurations. The script opens a temporary portable copy.
param(
    [ValidateSet('Debug', 'Release', 'RelWithDebInfo', 'MinSizeRel')]
    [string[]]$Configurations = @('Debug', 'Release'),
    [ValidateRange(1, 100)] [int]$Runs = 3,
    [ValidateRange(1, 120)] [int]$PageSteps = 30,
    [string]$BuildDirectory = (Join-Path (Split-Path -Parent $PSScriptRoot) 'build')
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if (!('EcPerfWin' -as [type])) {
    Add-Type @"
using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

public static class EcPerfWin {
    [DllImport("user32.dll", SetLastError = true)]
    public static extern bool PostMessage(IntPtr hwnd, uint message, IntPtr wParam, IntPtr lParam);

    public static bool PageDown(IntPtr window) {
        return PostMessage(window, 0x0100, new IntPtr(0x22), IntPtr.Zero) &&
            PostMessage(window, 0x0101, new IntPtr(0x22), IntPtr.Zero);
    }

    public static string ReadSnapshot(string path) {
        if (!File.Exists(path)) return null;
        using (var file = new FileStream(path, FileMode.Open, FileAccess.Read,
                   FileShare.ReadWrite | FileShare.Delete))
        using (var input = new StreamReader(file, Encoding.UTF8))
            return input.ReadToEnd();
    }

    public static void WriteSample(string path, int bytes) {
        byte[] line = Encoding.ASCII.GetBytes("static int editcraft_baseline = 42; /* WP-19 */\n");
        byte[] block = new byte[1024 * line.Length];
        for (int at = 0; at < block.Length; at += line.Length)
            Buffer.BlockCopy(line, 0, block, at, line.Length);
        using (var output = File.Create(path)) {
            while (bytes > 0) {
                int count = Math.Min(bytes, block.Length);
                output.Write(block, 0, count);
                bytes -= count;
            }
        }
    }
}
"@
}

function Read-Snapshot([string]$Path) {
    $raw = [EcPerfWin]::ReadSnapshot($Path)
    if ($raw) { return ConvertFrom-Json -InputObject $raw }
}

function Wait-Snapshot([string]$Path, [scriptblock]$Condition, [Diagnostics.Stopwatch]$Clock, [int]$TimeoutMs, [string]$Description) {
    do {
        $state = Read-Snapshot $Path
        if ($state -and (& $Condition $state)) {
            return [pscustomobject]@{ State = $state; Ms = $Clock.Elapsed.TotalMilliseconds }
        }
        Start-Sleep -Milliseconds 2
    } while ($Clock.ElapsedMilliseconds -lt $TimeoutMs)
    throw "Timed out waiting for $Description in $Path. Last snapshot: $($state | ConvertTo-Json -Depth 4 -Compress)"
}

function Get-Percentile([double[]]$Samples, [double]$Percentile) {
    $sorted = @($Samples | Sort-Object)
    $index = [math]::Max(0, [math]::Ceiling($Percentile * $sorted.Count) - 1)
    return [math]::Round($sorted[$index], 1)
}

$BuildDirectory = (Resolve-Path -LiteralPath $BuildDirectory).Path
$reportPath = Join-Path $BuildDirectory ('wp19-win32-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff') + '.json')
$temp = (Resolve-Path -LiteralPath ([IO.Path]::GetTempPath())).Path
$root = Join-Path $temp ('editcraft-wp19-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $root | Out-Null
$results = [Collections.Generic.List[object]]::new()
$scenarios = [ordered]@{ 'empty' = 0; '2KiB' = 2048; '1MiB' = 1048576; '10MB' = 10000000 }

try {
    foreach ($scenario in $scenarios.Keys) {
        if ($scenarios[$scenario]) {
            [EcPerfWin]::WriteSample((Join-Path $root "$scenario.c"), $scenarios[$scenario])
        }
    }
    foreach ($configuration in $Configurations) {
        $build = Join-Path $BuildDirectory $configuration
        $runtime = Join-Path $root $configuration
        $config = Join-Path $runtime 'config'
        $session = Join-Path $config 'session.ini'
        New-Item -ItemType Directory -Path $config -Force | Out-Null
        Copy-Item -LiteralPath "$build/editcraft.exe" -Destination $runtime
        Copy-Item -LiteralPath "$build/assets" -Destination $runtime -Recurse
        foreach ($scenario in $scenarios.Keys) {
            $bytes = $scenarios[$scenario]
            for ($run = 1; $run -le $Runs; $run++) {
                $snapshot = Join-Path $runtime "$scenario-$run.json"
                @('[preferences]', 'reload_files=0', 'reload_buffers=0') | Set-Content -LiteralPath $session -Encoding ASCII
                $arguments = @('--inspect-file', ('"' + $snapshot + '"'))
                if ($bytes) { $arguments += ('"' + (Join-Path $root "$scenario.c") + '"') }
                $clock = [Diagnostics.Stopwatch]::StartNew()
                $process = Start-Process -FilePath "$runtime/editcraft.exe" -ArgumentList $arguments -WorkingDirectory $runtime -PassThru
                try {
                    $ready = Wait-Snapshot $snapshot { param($s) $s.status -eq 'ready' -and $s.document -and $s.document.bytes -eq $bytes } $clock 15000 'the first presented frame'
                    $process.Refresh()
                    $window = $process.MainWindowHandle
                    if (!$window) { throw 'The editor did not expose a window on this desktop.' }
                    $samples = [Collections.Generic.List[double]]::new()
                    $beforeEdit = $ready.State.document.caret.byte
                    if ($bytes -ge 1048576) {
                        # The first Page Down can leave the original page visible.
                        $clock.Restart()
                        if (![EcPerfWin]::PageDown($window)) { throw 'Could not post Page Down.' }
                        $primed = Wait-Snapshot $snapshot { param($s) $s.status -eq 'ready' -and $s.document.caret.line -gt 1 } $clock 4000 'the first Page Down'
                        $topLine = $primed.State.document.top_line
                        for ($step = 0; $step -lt $PageSteps; $step++) {
                            $clock.Restart()
                            if (![EcPerfWin]::PageDown($window)) { throw 'Could not post Page Down.' }
                            $scrolled = Wait-Snapshot $snapshot { param($s) $s.status -eq 'ready' -and $s.document.top_line -gt $topLine } $clock 4000 "Page Down $($step + 1)"
                            $samples.Add($scrolled.Ms)
                            $topLine = $scrolled.State.document.top_line
                            $beforeEdit = $scrolled.State.document.caret.byte
                        }
                    }

                    $expectedCaret = $beforeEdit + 1
                    $clock.Restart()
                    if (![EcPerfWin]::PostMessage($window, 0x0102, [IntPtr]122, [IntPtr]::Zero)) { throw 'Could not post a character.' }
                    $edited = Wait-Snapshot $snapshot {
                        param($s) $s.status -eq 'ready' -and $s.document.modified -and
                            $s.document.bytes -eq ($bytes + 1) -and $s.document.caret.byte -eq $expectedCaret
                    } $clock 4000 'the inserted character'
                    $process.Refresh()
                    $peak = [math]::Round($process.PeakWorkingSet64 / 1MB, 1)
                    if (![EcPerfWin]::PostMessage($window, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) -or
                        !$process.WaitForExit(15000) -or $process.ExitCode -ne 0) { throw 'The editor did not close successfully.' }
                    if ((Read-Snapshot $snapshot).status -ne 'closed' -or !(Select-String -LiteralPath $session -Pattern ('^1\.caret=' + $expectedCaret + '$') -Quiet)) {
                        throw 'The editor did not publish closed status and save the edited caret in the session.'
                    }

                    $results.Add([pscustomobject]@{
                        configuration = $configuration
                        sample = $scenario
                        file_bytes = $bytes
                        run = $run
                        renderer_override = $env:CUI_RENDERER
                        first_present_ms = [math]::Round($ready.Ms, 1)
                        page_steps = $samples.Count
                        page_p50_ms = $(if ($samples.Count) { Get-Percentile ($samples.ToArray()) 0.5 })
                        page_p95_ms = $(if ($samples.Count) { Get-Percentile ($samples.ToArray()) 0.95 })
                        page_max_ms = $(if ($samples.Count) { Get-Percentile ($samples.ToArray()) 1.0 })
                        page_ms = $samples.ToArray()
                        insert_ms = [math]::Round($edited.Ms, 1)
                        peak_mib = $peak
                    })
                } finally {
                    if (!$process.HasExited) { $process.Kill(); $process.WaitForExit(4000) | Out-Null }
                    $process.Dispose()
                }
            }
        }
    }
    ConvertTo-Json -InputObject ($results.ToArray()) -Depth 4 | Set-Content -LiteralPath $reportPath -Encoding UTF8
    $results | Format-Table configuration, sample, run, first_present_ms, page_p50_ms, page_p95_ms, insert_ms, peak_mib -AutoSize
    Write-Output "Detailed JSON: $reportPath"
} finally {
    $resolved = (Resolve-Path -LiteralPath $root).Path
    if ((Split-Path -Parent $resolved) -eq $temp.TrimEnd('\') -and (Split-Path -Leaf $resolved) -match '^editcraft-wp19-[0-9a-f]{32}$') {
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
