param(
  [int]$Seconds = 600,
  [string]$OutDir = "captures"
)

$ErrorActionPreference = "SilentlyContinue"
 New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$logPath = Join-Path $OutDir ("usb-monitor-" + $stamp + ".log")
function Log($msg) {
  $line = "[{0}] {1}" -f (Get-Date -Format "HH:mm:ss.fff"), $msg
  Write-Host $line
  Add-Content -Path $logPath -Value $line -Encoding UTF8
}

function Get-UsbSnapshot {
  $items = @{}
  Get-PnpDevice -PresentOnly | ForEach-Object {
    if ($_.InstanceId -like "USB\*" -or $_.InstanceId -like "USBSTOR\*" -or $_.InstanceId -like "FTDIBUS\*" -or $_.Class -in @("Ports","USB","Net","WPD","Unknown")) {
      $items[$_.InstanceId] = $_
    }
  }
  return $items
}

$ports0 = [System.IO.Ports.SerialPort]::GetPortNames() -join ","
Log "START monitor; initial COM ports: $ports0"
Log "Log file: $logPath"
$prev = Get-UsbSnapshot
Log ("Baseline USB-ish devices: " + $prev.Count)

$sw = [Diagnostics.Stopwatch]::StartNew()
while ($sw.Elapsed.TotalSeconds -lt $Seconds) {
  Start-Sleep -Milliseconds 800
  $cur = Get-UsbSnapshot
  foreach ($id in $cur.Keys) {
    if (-not $prev.ContainsKey($id)) {
      $d = $cur[$id]
      Log "NEW DEVICE: $($d.FriendlyName) | Class=$($d.Class) | Status=$($d.Status) | InstanceId=$id"
      $props = @("DEVPKEY_Device_BusReportedDeviceDesc","DEVPKEY_Device_Manufacturer","DEVPKEY_Device_HardwareIds","DEVPKEY_Device_Service")
      foreach ($k in $props) {
        $p = Get-PnpDeviceProperty -InstanceId $id -KeyName $k
        if ($p.Data) { Log ("  " + $k + " = " + ($p.Data -join " | ")) }
      }
      $com = [System.IO.Ports.SerialPort]::GetPortNames() -join ","
      Log "  COM ports now: $com"
    }
  }
  foreach ($id in $prev.Keys) {
    if (-not $cur.ContainsKey($id)) {
      $d = $prev[$id]
      Log "REMOVED: $($d.FriendlyName) | Class=$($d.Class) | InstanceId=$id"
      $com = [System.IO.Ports.SerialPort]::GetPortNames() -join ","
      Log "  COM ports now: $com"
    }
  }
  $prev = $cur
}
Log "END monitor"
