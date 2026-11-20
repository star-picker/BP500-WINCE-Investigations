param(
  [string]$Port = "COM5",
  [int]$Baud = 115200,
  [int]$Seconds = 30,
  [string]$OutDir = "captures"
)

$ErrorActionPreference = "Stop"
$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$logPath = Join-Path $OutDir ("serial-" + $Port + "-" + $Baud + "-" + $stamp + ".log")
$binPath = Join-Path $OutDir ("serial-" + $Port + "-" + $Baud + "-" + $stamp + ".bin")

Write-Host "Ports:" ([System.IO.Ports.SerialPort]::GetPortNames() -join ", ")
Write-Host "Opening $Port @ $Baud 8N1, capture $Seconds s -> $logPath"
Write-Host "NOW: power-cycle / reset the device."

$sp = New-Object System.IO.Ports.SerialPort
$sp.PortName = $Port
$sp.BaudRate = $Baud
$sp.Parity = [System.IO.Ports.Parity]::None
$sp.DataBits = 8
$sp.StopBits = [System.IO.Ports.StopBits]::One
$sp.Handshake = [System.IO.Ports.Handshake]::None
$sp.ReadTimeout = 250
$sp.WriteTimeout = 250
$sp.DtrEnable = $false
$sp.RtsEnable = $false

try {
  $sp.Open()
} catch {
  Write-Host "OPEN FAILED: $($_.Exception.Message)"
  exit 1
}

$sw = [System.Diagnostics.Stopwatch]::StartNew()
$bytes = New-Object System.Collections.Generic.List[byte]
$text = New-Object System.Text.StringBuilder
$lastData = $false

while ($sw.Elapsed.TotalSeconds -lt $Seconds) {
  try {
    $n = $sp.BytesToRead
    if ($n -gt 0) {
      $buf = New-Object byte[] $n
      $read = $sp.Read($buf, 0, $n)
      for ($i = 0; $i -lt $read; $i++) { $bytes.Add($buf[$i]) }
      $s = [System.Text.Encoding]::ASCII.GetString($buf, 0, $read)
      [void]$text.Append($s)
      Write-Host -NoNewline $s
      $lastData = $true
    } else {
      Start-Sleep -Milliseconds 50
    }
  } catch [System.TimeoutException] {
    if ($lastData) { Write-Host ""; $lastData = $false }
  }
}

$sp.Close()
[System.IO.File]::WriteAllBytes($binPath, $bytes.ToArray())
[System.IO.File]::WriteAllText($logPath, $text.ToString(), [System.Text.Encoding]::UTF8)
Write-Host ""
Write-Host "Captured $($bytes.Count) bytes."
Write-Host "Log: $logPath"
Write-Host "Bin: $binPath"
