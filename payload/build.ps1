# build.ps1 - build the hwemul APBH-DMA NAND payload (docs/payload-abi.md)
#
#   payload/payload.elf   linked ELF (entry nand_payload_entry at 0x3940)
#   payload/payload.map   linker map
#   payload/payload.bin   raw image to upload at 0x3940
#   payload/payload_meta.json  size / entry / symbols
#
# Fails loudly if:
#   - compilation or linking fails
#   - the entry symbol is not exactly 0x3940
#   - the image is larger than 0x26C0 bytes
#   - any undefined external symbol remains
#
# Toolchain: LLVM 22 (clang --target=arm-none-eabi, ld.lld).  No libc/libgcc.

$ErrorActionPreference = 'Stop'

$LLVM    = 'C:\Program Files\LLVM\bin'
$clang   = Join-Path $LLVM 'clang.exe'
$lld     = Join-Path $LLVM 'ld.lld.exe'
$objcopy = Join-Path $LLVM 'llvm-objcopy.exe'
$nm      = Join-Path $LLVM 'llvm-nm.exe'
$objdump = Join-Path $LLVM 'llvm-objdump.exe'

$dir     = $PSScriptRoot
$src     = Join-Path $dir 'nand_payload.c'
$lds     = Join-Path $dir 'payload.lds'
$obj     = Join-Path $dir 'nand_payload.o'
$elf     = Join-Path $dir 'payload.elf'
$map     = Join-Path $dir 'payload.map'
$bin     = Join-Path $dir 'payload.bin'
$meta    = Join-Path $dir 'payload_meta.json'

$MAX_SIZE = 0x26C0
$ENTRY    = 0x3A00
$DATA_BASE = 0x6000

function Fail([string]$msg) {
    Write-Host "BUILD FAILED: $msg" -ForegroundColor Red
    exit 1
}

foreach ($t in @($clang, $lld, $objcopy, $nm)) {
    if (-not (Test-Path $t)) { Fail "missing tool: $t" }
}

# --- compile ---------------------------------------------------------------
# -ffreestanding -nostdlib -fno-builtin keeps libc/libgcc out; the source uses
# no 64-bit divide and no division/modulo at all.  -marm: hwemul CALLs in ARM.
$cargs = @(
    '--target=arm-none-eabi',
    '-mcpu=arm926ej-s', '-marm', '-mfloat-abi=soft',
    '-ffreestanding', '-nostdlib', '-fno-builtin',
    '-fno-stack-protector', '-fno-pic', '-fno-pie',
    '-mno-unaligned-access',
    '-O2', '-Wall', '-Wextra',
    '-c', $src, '-o', $obj
)
Write-Host "CC  $src"
& $clang @cargs
if ($LASTEXITCODE -ne 0) { Fail "clang failed with exit code $LASTEXITCODE" }

# --- link ------------------------------------------------------------------
$largs = @(
    '-T', $lds,
    '-Map', $map,
    '--no-undefined',
    '-o', $elf,
    $obj
)
Write-Host "LD  $elf"
& $lld @largs
if ($LASTEXITCODE -ne 0) { Fail "ld.lld failed with exit code $LASTEXITCODE" }

# --- flatten ---------------------------------------------------------------
& $objcopy -O binary $elf $bin
if ($LASTEXITCODE -ne 0) { Fail "llvm-objcopy failed with exit code $LASTEXITCODE" }

# --- checks ----------------------------------------------------------------
$size = (Get-Item $bin).Length
if ($size -gt $MAX_SIZE) {
    Fail ("image is 0x{0:X} bytes, limit is 0x{1:X}" -f $size, $MAX_SIZE)
}

$nmOut = & $nm -n $elf
$entryLine = $nmOut | Where-Object { $_ -match '^([0-9a-fA-F]{8}) [Tt] nand_payload_entry$' }
if (-not $entryLine) { Fail "nand_payload_entry symbol not found in $elf" }
$entryAddr = [Convert]::ToUInt32(($entryLine -split '\s+')[0], 16)
if ($entryAddr -ne $ENTRY) {
    Fail ("entry nand_payload_entry is 0x{0:X8}, expected 0x{1:X8}" -f $entryAddr, $ENTRY)
}

$undef = & $nm -u $elf
if ($undef -and ($undef | Where-Object { $_.Trim() -ne '' })) {
    Fail ("undefined symbols: " + (($undef | Where-Object { $_.Trim() -ne '' }) -join ', '))
}

# every allocated section must end below the page data buffer
$hdr = & $objdump -h $elf
$badSec = $null
foreach ($line in $hdr) {
    if ($line -match '^\s*\d+\s+(\.\S+)\s+([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+([0-9a-fA-F]+)') {
        $sec = $Matches[1]
        $addr = [Convert]::ToUInt32($Matches[3], 16)
        $sz   = [Convert]::ToUInt32($Matches[2], 16)
        if (($sec -notmatch '^\.(debug|ARM\.attributes|symtab|strtab|shstrtab)') -and $sz -gt 0 -and (($addr + $sz) -gt $DATA_BASE)) {
            $badSec = ("{0} ends at 0x{1:X8}" -f $sec, ($addr + $sz))
        }
    }
}
if ($badSec) { Fail "section beyond 0x6000: $badSec" }

# --- metadata --------------------------------------------------------------
$syms = @()
foreach ($line in $nmOut) {
    if ($line -match '^([0-9a-fA-F]{8}) ([TtDdBbRrWw]) (\S+)$') {
        $syms += [ordered]@{
            name = $Matches[3]
            addr = ('0x{0:X8}' -f [Convert]::ToUInt32($Matches[1], 16))
            type = $Matches[2]
        }
    }
}
$json = [ordered]@{
    file      = 'payload.bin'
    size      = $size
    size_hex  = ('0x{0:X}' -f $size)
    max_size  = ('0x{0:X}' -f $MAX_SIZE)
    load_addr = '0x3A00'
    entry     = ('0x{0:X8}' -f $entryAddr)
    symbols   = $syms
}
$json | ConvertTo-Json -Depth 5 | Set-Content -Path $meta -Encoding ASCII

Write-Host ("OK  {0} bytes (0x{1:X}) / max 0x{2:X}; entry 0x{3:X8}; symbols {4}" -f $size, $size, $MAX_SIZE, $entryAddr, $syms.Count) -ForegroundColor Green
Write-Host "    elf: $elf"
Write-Host "    bin: $bin"
Write-Host "    map: $map"
Write-Host "    meta: $meta"
exit 0
