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

    $connectDeadline = [DateTime]::UtcNow.AddSeconds(10)
    while ([DateTime]::UtcNow -lt $connectDeadline) {
        $candidate = [System.IO.Pipes.NamedPipeClientStream]::new('.', $pipeName, [System.IO.Pipes.PipeDirection]::InOut)
        try {
            $candidate.Connect(150)
            if ($candidate.IsConnected) {
                $pipe = $candidate
                break
            }
        } catch {
        }
        $candidate.Dispose()
        Start-Sleep -Milliseconds 10
    }
    if ($null -eq $pipe) {
        throw 'Timed out waiting for the VolRoute test pipe.'
    }
    $startupMs = $startWatch.Elapsed.TotalMilliseconds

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

    Send-VolRouteCommand 'quit' | Out-Null
    if (-not $process.WaitForExit(5000)) {
        throw 'VolRoute did not exit after the quit command.'
    }

    $results = @(
        [pscustomobject]@{ Metric = 'Startup to test pipe'; Value = ('{0:N0} ms' -f $startupMs); Threshold = '<= 300 ms'; Pass = ($startupMs -le 300) },
        [pscustomobject]@{ Metric = 'Hidden private working set'; Value = ('{0:N2} MB' -f ($hiddenBytes / 1MB)); Threshold = '<= 15 MB'; Pass = ($hiddenBytes -le 15MB) },
        [pscustomobject]@{ Metric = 'Panel open private working set'; Value = ('{0:N2} MB' -f ($panelBytes / 1MB)); Threshold = '<= 30 MB'; Pass = ($panelBytes -le 30MB) },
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
