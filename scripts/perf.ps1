param(
    [ValidateRange(5, 300)]
    [int]$IdleSeconds = 60
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root 'build\vs2022\Release\VolRoute.exe'

if (-not (Test-Path $exe)) {
    throw "VolRoute.exe was not found. Run scripts\build.ps1 first."
}
if (Get-Process -Name VolRoute -ErrorAction SilentlyContinue) {
    throw 'Close the running VolRoute instance before running the performance check.'
}

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class VolRoutePipeProbe {
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern IntPtr CreateFileW(string name, uint access, uint share, IntPtr security, uint disposition, uint flags, IntPtr template);
}
'@
$tempDir = Join-Path $env:TEMP ("volroute-perf-" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $tempDir | Out-Null
$pipeName = "volroute-perf-$PID"

$startInfo = [System.Diagnostics.ProcessStartInfo]::new()
$startInfo.FileName = $exe
$startInfo.Arguments = "--e2e-pipe=$pipeName"
$startInfo.UseShellExecute = $false
$startInfo.WorkingDirectory = $root
$startInfo.Environment['VOLROUTE_DATA_DIR'] = $tempDir

$process = [System.Diagnostics.Process]::new()
$process.StartInfo = $startInfo
$pipe = $null
$writer = $null
$reader = $null

function Send-VolRouteCommand {
    param([string]$Command)
    $writer.WriteLine($Command)
    return $reader.ReadLine()
}

function Get-PrivateWorkingSetBytes {
    param([int]$ProcessId)
    $row = Get-CimInstance -ClassName Win32_PerfFormattedData_PerfProc_Process -Filter "IDProcess=$ProcessId"
    if ($null -ne $row) {
        return [int64]$row.WorkingSetPrivate
    }
    $p = Get-Process -Id $ProcessId
    return [int64]$p.PrivateMemorySize64
}

try {
    $startWatch = [System.Diagnostics.Stopwatch]::StartNew()
    [void]$process.Start()

    # Poll the pipe with CreateFileW so .NET named-pipe client initialization does not distort the
    # startup measurement.
    $pipeHandle = [IntPtr](-1)
    while ($startWatch.ElapsedMilliseconds -lt 10000) {
        $candidate = [VolRoutePipeProbe]::CreateFileW("\\.\pipe\$pipeName", [uint32]3221225472, 0, [IntPtr]::Zero, 3, 0,
            [IntPtr]::Zero)
        if ($candidate -ne [IntPtr](-1) -and $candidate -ne [IntPtr]::Zero) {
            $pipeHandle = $candidate
            break
        }
        Start-Sleep -Milliseconds 2
    }
    if ($pipeHandle -eq [IntPtr](-1) -or $pipeHandle -eq [IntPtr]::Zero) {
        throw 'Timed out waiting for the VolRoute test pipe.'
    }
    $startWatch.Stop()
    $startupMs = $startWatch.Elapsed.TotalMilliseconds

    $pipe = [System.IO.FileStream]::new([Microsoft.Win32.SafeHandles.SafeFileHandle]::new($pipeHandle, $true),
        [System.IO.FileAccess]::ReadWrite, 4096, $false)
    $utf8 = [System.Text.UTF8Encoding]::new($false)
    $writer = [System.IO.StreamWriter]::new($pipe, $utf8, 4096, $true)
    $writer.AutoFlush = $true
    $reader = [System.IO.StreamReader]::new($pipe, $utf8, $false, 4096, $true)

    $ready = Send-VolRouteCommand 'state'
    if (-not $ready -or -not ($ready | ConvertFrom-Json).ok) {
        throw 'VolRoute did not answer the state command.'
    }
    Start-Sleep -Milliseconds 500

    $process.Refresh()
    $hiddenBefore = Get-PrivateWorkingSetBytes -ProcessId $process.Id

    $cpuBefore = $process.TotalProcessorTime.TotalSeconds
    $idleWatch = [System.Diagnostics.Stopwatch]::StartNew()
    Start-Sleep -Seconds $IdleSeconds
    $idleWatch.Stop()
    $process.Refresh()
    $cpuAfter = $process.TotalProcessorTime.TotalSeconds
    $idleCpuPercent = ($cpuAfter - $cpuBefore) / $idleWatch.Elapsed.TotalSeconds / [Environment]::ProcessorCount * 100.0

    $hiddenAfter = Get-PrivateWorkingSetBytes -ProcessId $process.Id
    $hiddenBytes = [Math]::Max($hiddenBefore, $hiddenAfter)

    Send-VolRouteCommand 'show' | Out-Null
    Start-Sleep -Milliseconds 600
    $panelState = Send-VolRouteCommand 'state' | ConvertFrom-Json
    if (-not $panelState.flyoutVisible) {
        throw 'The panel did not open during the performance check.'
    }
    $panelBytes = Get-PrivateWorkingSetBytes -ProcessId $process.Id

    Send-VolRouteCommand 'hide' | Out-Null
    Start-Sleep -Milliseconds 500
    $closedState = Send-VolRouteCommand 'state' | ConvertFrom-Json
    if ($closedState.flyoutVisible) {
        throw 'The panel did not close during the performance check.'
    }
    $hiddenAfterCloseBytes = Get-PrivateWorkingSetBytes -ProcessId $process.Id

    Send-VolRouteCommand 'quit' | Out-Null
    if (-not $process.WaitForExit(5000)) {
        throw 'VolRoute did not exit after the quit command.'
    }

    $results = @(
        [pscustomobject]@{ Metric = 'Startup to test pipe'; Value = ('{0:N0} ms' -f $startupMs); Threshold = '<= 300 ms'; Pass = ($startupMs -le 300) },
        [pscustomobject]@{ Metric = 'Hidden private working set'; Value = ('{0:N2} MB' -f ($hiddenBytes / 1MB)); Threshold = '<= 15 MB'; Pass = ($hiddenBytes -le 15MB) },
        [pscustomobject]@{ Metric = 'Panel open private working set'; Value = ('{0:N2} MB' -f ($panelBytes / 1MB)); Threshold = '<= 30 MB'; Pass = ($panelBytes -le 30MB) },
        [pscustomobject]@{ Metric = 'Hidden private working set after closing panel'; Value = ('{0:N2} MB' -f ($hiddenAfterCloseBytes / 1MB)); Threshold = '<= 15 MB'; Pass = ($hiddenAfterCloseBytes -le 15MB) },
        [pscustomobject]@{ Metric = "Idle CPU over $IdleSeconds s"; Value = ('{0:N3} %' -f $idleCpuPercent); Threshold = '< 0.1 %'; Pass = ($idleCpuPercent -lt 0.1) }
    )

    $results | Format-Table -AutoSize | Out-String | Write-Host
    if ($results | Where-Object { -not $_.Pass }) {
        exit 1
    }
}
finally {
    if ($writer) { $writer.Dispose() }
    if ($reader) { $reader.Dispose() }
    if ($pipe) { $pipe.Dispose() }
    if ($process -and -not $process.HasExited) {
        try { $process.Kill() } catch {}
    }
    Remove-Item -Path $tempDir -Recurse -Force -ErrorAction SilentlyContinue
}
