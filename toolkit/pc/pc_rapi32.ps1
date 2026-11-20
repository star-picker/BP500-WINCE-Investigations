
$ErrorActionPreference = "Stop"
Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public static class Rapi {
  [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Ansi)]
  public struct FD {
    public uint dwFileAttributes;
    public uint c1lo, c1hi, a2lo, a2hi, w3lo, w3hi;
    public uint nFileSizeHigh, nFileSizeLow, dwOID;
    [MarshalAs(UnmanagedType.ByValTStr, SizeConst=260)] public string cFileName;
  }
  [DllImport("rapi.dll", SetLastError=false)] public static extern int CeRapiInit();
  [DllImport("rapi.dll")] public static extern int CeRapiUninit();
  [DllImport("rapi.dll", CharSet=CharSet.Ansi)] public static extern IntPtr CeFindFirstFile(string name, ref FD data);
  [DllImport("rapi.dll", CharSet=CharSet.Ansi)] public static extern bool CeFindNextFile(IntPtr h, ref FD data);
  [DllImport("rapi.dll")] public static extern bool CeFindClose(IntPtr h);
  [DllImport("rapi.dll", CharSet=CharSet.Ansi)] public static extern IntPtr CeCreateFile(string name, uint access, uint share, IntPtr sec, uint create, uint flags, IntPtr tmpl);
  [DllImport("rapi.dll")] public static extern bool CeReadFile(IntPtr h, byte[] buf, uint n, ref uint read, IntPtr ov);
  [DllImport("rapi.dll")] public static extern bool CeCloseHandle(IntPtr h);
}
"@
$hr = [Rapi]::CeRapiInit()
"CeRapiInit hr=0x{0:X8}" -f $hr
if ($hr -eq 0) {
  $fd = New-Object Rapi+FD
  $h = [Rapi]::CeFindFirstFile("\*.*", [ref]$fd)
  "handle=$h"
  if ($h -ne [IntPtr]::Zero -and $h.ToInt64() -ne -1) {
     $n=0
     while ($true) {
        "{0}  attr=0x{1:X} size={2}" -f $fd.cFileName, $fd.dwFileAttributes, (($fd.nFileSizeHigh -shl 32) -bor $fd.nFileSizeLow)
        $n++
        if (-not [Rapi]::CeFindNextFile($h, [ref]$fd)) { break }
     }
     [void][Rapi]::CeFindClose($h)
  }
  [void][Rapi]::CeRapiUninit()
}
