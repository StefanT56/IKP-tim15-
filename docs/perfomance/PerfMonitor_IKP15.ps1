# IKP Projekat 15 - pracenje performansi serverskog procesa
# Pokrenuti u Windows PowerShell:
# powershell.exe -NoProfile -ExecutionPolicy Bypass -File "C:\Users\Korisnik\Desktop\IKP\PerfMonitor_IKP15.ps1"

$processName = 'IKP_Projekat_15'
$outputFolder = $PSScriptRoot
$outputPath = Join-Path $outputFolder 'PerfMetrics.csv'
$cores = [Environment]::ProcessorCount
$previousCpu = $null
$previousTime = $null
$threadCountersAvailable = $true
$tcpCountersAvailable = $true

if (-not (Test-Path -LiteralPath $outputFolder)) {
    New-Item -Path $outputFolder -ItemType Directory -Force | Out-Null
}

# Prethodni rezultat se ne prepisuje.
if (Test-Path -LiteralPath $outputPath) {
    $stamp = Get-Date -Format 'yyyyMMdd_HHmmss_fff'
    $backup = Join-Path $outputFolder "PerfMetrics_$stamp.csv"
    Move-Item -LiteralPath $outputPath -Destination $backup
    Write-Host "Prethodni CSV sacuvan: $backup"
}

Write-Host '============================================='
Write-Host ' IKP 15 - PERFORMANCE MONITOR'
Write-Host '============================================='
Write-Host "Proces: $processName"
Write-Host "CSV: $outputPath"
Write-Host "Logicki procesori: $cores"
Write-Host 'Pokreni StressTests2. Server ugasi tek kada se test zavrsi.'
Write-Host 'Za rucni prekid mjerenja: Ctrl+C u ovom prozoru.'
Write-Host ''

$started = $false

while ($true) {
    $p = Get-Process -Name $processName -ErrorAction SilentlyContinue | Select-Object -First 1

    if ($null -eq $p) {
        if ($started) {
            Write-Host '[INFO] Serverski proces je zavrsen. Snimanje zaustavljeno.'
        } else {
            Write-Warning 'Server nije pokrenut. Prvo pokreni IKP_Projekat_15.exe, pa ovu skriptu.'
        }
        break
    }

    $started = $true
    $now = Get-Date
    $cpuTotal = $p.TotalProcessorTime.TotalSeconds
    $cpuPercent = $null

    if ($null -ne $previousCpu -and $null -ne $previousTime) {
        $elapsedSeconds = ($now - $previousTime).TotalSeconds
        if ($elapsedSeconds -gt 0) {
            $cpuPercent = [math]::Round((100.0 * ($cpuTotal - $previousCpu)) / ($elapsedSeconds * $cores), 2)
        }
    }

    $ramMB = [math]::Round($p.WorkingSet64 / 1MB, 2)
    $privateMB = [math]::Round($p.PrivateMemorySize64 / 1MB, 2)
    $threadCount = $p.Threads.Count
    $handleCount = $p.HandleCount

    $contextSwitchesPerSec = $null
    if ($threadCountersAvailable) {
        try {
            $threads = @(Get-CimInstance -ClassName Win32_PerfFormattedData_PerfProc_Thread -Filter "IDProcess = $($p.Id)" -ErrorAction Stop)
            if ($threads.Count -gt 0) {
                $contextSwitchesPerSec = ($threads | Measure-Object -Property ContextSwitchesPerSec -Sum).Sum
            }
        } catch {
            $threadCountersAvailable = $false
            Write-Warning "Brojac context switch-eva nije dostupan: $($_.Exception.Message)"
        }
    }

    # Sistemski TCPv4 brojac, NE samo saobracaj IKP servera.
    $tcpSegmentsPerSec = $null
    if ($tcpCountersAvailable) {
        try {
            $tcpData = Get-CimInstance -ClassName Win32_PerfFormattedData_Tcpip_TCPv4 -ErrorAction Stop | Select-Object -First 1
            if ($null -ne $tcpData) {
                $tcpSegmentsPerSec = $tcpData.SegmentsPersec
            }
        } catch {
            $tcpCountersAvailable = $false
            Write-Warning "TCPv4 brojac nije dostupan: $($_.Exception.Message)"
        }
    }

    $row = [PSCustomObject]@{
        Time = $now.ToString('yyyy-MM-dd HH:mm:ss.fff')
        PID = $p.Id
        CPU_Percent = $cpuPercent
        RAM_MB = $ramMB
        Private_MB = $privateMB
        Threads = $threadCount
        Handles = $handleCount
        ContextSwitchesPerSec = $contextSwitchesPerSec
        TCPv4_SegmentsPerSec = $tcpSegmentsPerSec
    }

    $row | Export-Csv -Path $outputPath -NoTypeInformation -Delimiter ';' -Append -Encoding UTF8

    $cpuDisplay = if ($null -eq $cpuPercent) { 'N/A' } else { "$cpuPercent" }
    $csDisplay = if ($null -eq $contextSwitchesPerSec) { 'N/A' } else { "$contextSwitchesPerSec" }

    $message = ('{0} | CPU: {1}% | RAM: {2} MB | Private: {3} MB | Threads: {4} | Handles: {5} | CS/s: {6}' -f $now.ToString('HH:mm:ss'), $cpuDisplay, $ramMB, $privateMB, $threadCount, $handleCount, $csDisplay)
    Write-Host $message

    $previousCpu = $cpuTotal
    $previousTime = $now
    Start-Sleep -Seconds 1
}

Write-Host ''
Write-Host "Zapisani rezultati: $outputPath"
