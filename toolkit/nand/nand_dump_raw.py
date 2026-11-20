#!/usr/bin/env python3
"""DEPRECATED - DO NOT USE ON HARDWARE. 0x10000 ABI stalls hwemul (PIPE error), requires full power cycle. Use toolkit/nand/nand_dump_run.py (0x3A00 ABI), see docs/nand-read-via-hwemul.md.

Original docstring: ABI runner for the hwemul NAND payload (docs/payload-abi.md).

Pipeline per operation:
  1. verify the hwemul device (version, features, SRAM layout),
  2. optionally write the payload binary to 0x10000 and read it back,
  3. zero CONTROL, fill CONTROL at 0x13F00 (magic/op/row/column/length/flags),
  4. CALL 0x10000 with a >= 3000 ms host timeout,
  5. poll RESULT at 0x13C00 for up to 2 s (magic/stage/status/extra/regs/debug),
  6. for op=page/oob read the payload bytes at 0x13000 and save
     <outdir>/page_%05d.bin.

The payload is the only entity that talks to NAND; this runner only reads and
writes ARM SRAM through hwemul. It never issues NAND program/erase commands.

Modes:
  python tools/nand_dump.py --op diag   --payload build/out/payload.bin
  python tools/nand_dump.py --op id     --payload build/out/payload.bin
  python tools/nand_dump.py --op page   --row 0      --payload build/out/payload.bin
  python tools/nand_dump.py --op page   --pages 0-15 --payload build/out/payload.bin --keep-going
  python tools/nand_dump.py --selftest              # smoke payload on hardware
  python tools/nand_dump.py --dry-run --op page --pages 0-3   # no USB access

Exit codes: 0 success, 1 runner/device error, 2 usage, 3 payload error,
            4 smoke selftest assertion failed.
"""

from __future__ import annotations

import argparse
import hashlib
import struct
import sys
import time
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent
ROOT = TOOLS_DIR.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import hwemul_dev as hw  # noqa: E402

# Fixed ABI addresses (docs/payload-abi.md).
PAYLOAD_BASE = 0x10000           # NOT 0x3940: that is hwemul's usb_buffer
CODE_LIMIT = 0x26C0             # 9920 bytes, 0x10000..0x126BF
DATA_BASE = 0x13000
DATA_MAX = 0x840                # 2112 bytes (2048 main + 64 OOB)
RESULT_BASE = 0x13C00
RESULT_MAGIC = 0x52455331       # "RES1"
RESULT_BYTES = 0xC0             # magic..descriptor dump
CONTROL_BASE = 0x13F00
CONTROL_MAGIC = 0x504C4459      # "PLDY"
CONTROL_BYTES = 0x20

OP_DIAG = 0
OP_ID = 1
OP_PAGE = 2
OP_OOB = 3

DEFAULT_LENGTH = {OP_DIAG: 0, OP_ID: 8, OP_PAGE: DATA_MAX, OP_OOB: 64}

# Known stage codes (payload-specific values are printed numerically).
STAGE_NAMES = {
    0x11: "smoke payload complete (build/smoke.c)",
}
STATUS_NAMES = {
    0: "success",
}

REG_NAMES = [
    "GPMI_CTRL0", "GPMI_CTRL1", "GPMI_TIMING0", "GPMI_TIMING1",
    "GPMI_STAT", "GPMI_DEBUG", "GPMI_VERSION",
    "APBH_CTRL0", "APBH_CTRL1", "APBH_DEVSEL", "APBH_DMA_BURST_SIZE",
    "CLKCTRL_GPMI", "CLKCTRL_APBH", "free0", "free1", "free2",
]

SMOKE_CANDIDATES = [
    ROOT / "build" / "out" / "smoke.bin",
    ROOT / "build" / "smoke.bin",
]

OP_NAMES = {OP_DIAG: "diag", OP_ID: "id", OP_PAGE: "page", OP_OOB: "oob"}
OP_BY_NAME = {name: op for op, name in OP_NAMES.items()}


class RunnerError(RuntimeError):
    pass


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def int_arg(text: str) -> int:
    return int(text, 0)


def parse_pages(text: str) -> tuple:
    parts = text.split("-")
    if len(parts) == 1:
        row = int(parts[0], 0)
        return row, row
    if len(parts) == 2:
        first, last = int(parts[0], 0), int(parts[1], 0)
        if first > last:
            raise RunnerError("--pages %s: first row > last row" % text)
        return first, last
    raise RunnerError("--pages expects N or A-B, got %r" % text)


def signed32(value: int) -> int:
    return value - 0x100000000 if value & 0x80000000 else value


def stage_name(stage: int) -> str:
    return STAGE_NAMES.get(stage, "payload-specific stage")


def status_name(status: int) -> str:
    value = signed32(status)
    if value in STATUS_NAMES:
        return STATUS_NAMES[value]
    if value < 0:
        return "payload error code (see debug string)"
    return "unknown positive status"


def describe_debug(raw: bytes) -> str:
    text = raw[0x60:0xA0].split(b"\0", 1)[0]
    return text.decode("ascii", "replace")


def parse_result(raw: bytes) -> dict:
    if len(raw) < 4:
        raise RunnerError("short RESULT read: %d bytes" % len(raw))
    magic, stage, status, extra = struct.unpack_from("<4I", raw, 0)
    words = struct.unpack_from("<%dI" % (len(raw) // 4), raw, 0) if len(raw) % 4 == 0 else ()
    regs = {}
    for i, name in enumerate(REG_NAMES):
        off = 0x20 + 4 * i
        if off + 4 <= len(raw):
            regs[name] = struct.unpack_from("<I", raw, off)[0]
    descriptors = []
    for i in range(8):
        off = 0xA0 + 4 * i
        if off + 4 <= len(raw):
            descriptors.append(struct.unpack_from("<I", raw, off)[0])
    return dict(
        raw=raw, magic=magic, stage=stage, status=status, extra=extra,
        signed_status=signed32(status), debug=describe_debug(raw),
        regs=regs, descriptors=descriptors, words=words,
    )


def print_result(res: dict, show_regs: bool = True) -> None:
    print("  RESULT  magic=0x%08x stage=0x%02x (%s) status=%d (%s) extra=0x%08x"
          % (res["magic"], res["stage"], stage_name(res["stage"]),
             res["signed_status"], status_name(res["status"]), res["extra"]))
    if res["debug"]:
        print("  debug   %s" % res["debug"])
    if show_regs and res["regs"]:
        print("  regs    " + " ".join("%s=0x%08x" % (k, v) for k, v in res["regs"].items()))
    if show_regs and res["descriptors"]:
        print("  dma     " + " ".join("%08x" % v for v in res["descriptors"]))
    print("  decode  stage 0x11=smoke complete; stage values are payload-specific.")
    print("          status 0=success, negative=payload error code (debug string).")


def verify_device(dev) -> dict:
    info = dev.info()
    print("device  %04x:%04x hwemul %s chip=0x%04x rev=%d supported=%s"
          % (info["vid"], info["pid"], info["version_str"],
             (info["stmp"] or {}).get("chipid", 0), (info["stmp"] or {}).get("rev", 0),
             (info["stmp"] or {}).get("supported")))
    errors = []
    if info["features"] is None:
        errors.append("device did not report features")
    else:
        if not info["features"] & 0x2:
            errors.append("hwemul does not advertise MEM feature")
        if not info["features"] & 0x4:
            errors.append("hwemul does not advertise CALL feature")
        print("features 0x%02x (%s)" % (info["features"], ",".join(info["feature_list"])))
    if info["version"] is None:
        errors.append("device did not report version")
    elif info["version"] != (2, 8, 2):
        print("WARNING: expected hwemul 2.8.2, got %s" % info["version_str"])
    if info["version"] and info["version"][0] != 2:
        errors.append("unsupported hwemul major version %d" % info["version"][0])
    stmp = info["stmp"] or {}
    if stmp.get("chipid") != 0x3780:
        print("WARNING: chip id 0x%04x, expected 0x3780 (i.MX233/STMP3780)"
              % stmp.get("chipid", 0))
    lay = info["layout"] or {}
    if lay:
        print("layout  code 0x%04x..0x%04x stack 0x%04x..0x%04x buffer 0x%04x..0x%04x"
              % (lay["code_start"], lay["code_end"], lay["stack_start"],
                 lay["stack_end"], lay["buffer_start"], lay["buffer_end"]))
        # Payload ABI lives at 0x10000..0x13FFF, i.e. OUTSIDE hwemul's
        # 0x3940..0x8000 USB transfer buffer (usb_buffer).  Verify no overlap.
        if (lay["buffer_start"] < PAYLOAD_BASE + CODE_LIMIT + 0x1000) and (lay["buffer_end"] > PAYLOAD_BASE):
            errors.append("hwemul buffer overlaps the payload ABI addresses")
    else:
        errors.append("device did not report SRAM layout")
    if errors:
        raise RunnerError("; ".join(errors))
    return info


def load_payload(dev, path: Path) -> bytes:
    if not path.is_file():
        raise RunnerError("payload not found: %s\n  build it first: "
                          "python build/build_payload.py --src <source.c> --name <name>" % path)
    data = path.read_bytes()
    if not data:
        raise RunnerError("payload is empty: %s" % path)
    if len(data) > CODE_LIMIT:
        raise RunnerError("payload is %d bytes, ABI code limit is %d (0x%x)"
                          % (len(data), CODE_LIMIT, CODE_LIMIT))
    dev.write(PAYLOAD_BASE, data)
    back = dev.read(PAYLOAD_BASE, len(data))
    if back != data:
        raise RunnerError("payload read-back mismatch at 0x%04x "
                          "(USB corruption or payload overwritten)" % PAYLOAD_BASE)
    print("payload %s: %d bytes -> 0x%04x, read-back OK, sha256 %s"
          % (path, len(data), PAYLOAD_BASE, sha256_bytes(data)))
    return data


def build_control(op: int, row: int, column: int, length: int, flags: int) -> bytes:
    if row < 0 or row > 0xFFFFFFFF:
        raise RunnerError("row out of range: %d" % row)
    if column < 0 or column > 0xFFFFFFFF:
        raise RunnerError("column out of range: %d" % column)
    if length < 0 or length > 0xFFFFFFFF:
        raise RunnerError("length out of range: %d" % length)
    return struct.pack("<8I", CONTROL_MAGIC & 0xFFFFFFFF, op & 0xFFFFFFFF,
                       row & 0xFFFFFFFF, column & 0xFFFFFFFF, length & 0xFFFFFFFF,
                       flags & 0xFFFFFFFF, 0, 0)


def poll_result(dev, poll_ms: int) -> dict:
    deadline = time.monotonic() + poll_ms / 1000.0
    raw = dev.read(RESULT_BASE, RESULT_BYTES)
    res = parse_result(raw)
    while res["magic"] != RESULT_MAGIC and time.monotonic() < deadline:
        time.sleep(0.02)
        raw = dev.read(RESULT_BASE, RESULT_BYTES)
        res = parse_result(raw)
    return res


def warn_slow(call_result) -> None:
    if call_result.elapsed_ms > 1500:
        print("WARNING: payload took %.0f ms; the ABI requires return in < 1200 ms"
              % call_result.elapsed_ms)
    if call_result.timed_out:
        print("note: CALL host transfer hit its timeout because hwemul omits the "
              "control status stage; device probe confirms the payload returned.")
    if call_result.elapsed_ms > 200:
        print("call %.0f ms (%s)" % (call_result.elapsed_ms, call_result.note))


def run_operation(dev, op: int, row: int, column: int, length: int, flags: int,
                  call_timeout_ms: int, poll_ms: int, quiet: bool = False) -> dict:
    # Zero the RESULT block so a stale magic cannot be mistaken for a new result.
    dev.write(RESULT_BASE, b"\0" * 0x100)
    dev.write(CONTROL_BASE, build_control(op, row, column, length, flags))
    call_result = dev.call(PAYLOAD_BASE, timeout_ms=call_timeout_ms)
    if not quiet:
        if call_result.timed_out:
            print("CALL 0x%04x executed in ~%.0f ms (host timeout, status stage "
                  "absent - expected)" % (PAYLOAD_BASE, call_result.elapsed_ms))
        else:
            print("CALL 0x%04x returned in %.1f ms" % (PAYLOAD_BASE, call_result.elapsed_ms))
        warn_slow(call_result)
    res = poll_result(dev, poll_ms)
    if res["magic"] != RESULT_MAGIC:
        raise RunnerError(
            "RESULT magic missing (got 0x%08x); payload did not finish or did not "
            "write the ABI result. stage=0x%x status=%d debug=%r"
            % (res["magic"], res["stage"], res["signed_status"], res["debug"]))
    return res


def save_page(dev, res: dict, row: int, want_length: int, outdir: Path) -> Path:
    nbytes = res["extra"]
    if not (0 < nbytes <= DATA_MAX):
        nbytes = want_length
    if nbytes <= 0 or nbytes > DATA_MAX:
        raise RunnerError("invalid page byte count %d (extra=0x%08x, requested=%d)"
                          % (nbytes, res["extra"], want_length))
    data = dev.read(DATA_BASE, nbytes)
    outdir.mkdir(parents=True, exist_ok=True)
    path = outdir / ("page_%05d.bin" % row)
    path.write_bytes(data)
    print("  page %5d  %d bytes -> %s" % (row, nbytes, path))
    return path


def op_diag(dev, args) -> int:
    res = run_operation(dev, OP_DIAG, 0, 0, 0, args.flags,
                        args.call_timeout_ms, args.poll_ms)
    print_result(res)
    return 0


def op_id(dev, args) -> int:
    length = args.length if args.length is not None else DEFAULT_LENGTH[OP_ID]
    if length > 8:
        raise RunnerError("op=id length must be <= 8, got %d" % length)
    res = run_operation(dev, OP_ID, args.row or 0, args.column, length, args.flags,
                        args.call_timeout_ms, args.poll_ms)
    print_result(res, show_regs=args.verbose)
    raw_bytes = res["extra"].to_bytes(4, "little")
    print("  NAND ID extra=0x%08x bytes=%s" % (res["extra"], " ".join("%02x" % b for b in raw_bytes)))
    if res["signed_status"] != 0:
        raise RunnerError("payload reported error %d" % res["signed_status"])
    return 0


def _page_rows(args) -> tuple:
    if args.pages is not None:
        if args.row is not None:
            raise RunnerError("use either --row or --pages, not both")
        return parse_pages(args.pages)
    row = args.row if args.row is not None else 0
    return row, row


def op_pages(dev, args, op: int) -> int:
    first, last = _page_rows(args)
    length = args.length if args.length is not None else DEFAULT_LENGTH[op]
    if op == OP_PAGE and length > DATA_MAX:
        raise RunnerError("op=page length must be <= %d, got %d" % (DATA_MAX, length))
    if op == OP_OOB and length > DATA_MAX:
        raise RunnerError("op=oob length must be <= %d, got %d" % (DATA_MAX, length))
    outdir = Path(args.outdir)
    total = last - first + 1
    print("plan: op=%d (%s) rows %d..%d (%d pages), column=%d length=%d flags=0x%x outdir=%s"
          % (op, OP_NAMES[op], first, last, total, args.column, length, args.flags, outdir))
    failures = []
    saved = []
    t0 = time.monotonic()
    for row in range(first, last + 1):
        try:
            res = run_operation(dev, op, row, args.column, length, args.flags,
                                args.call_timeout_ms, args.poll_ms, quiet=True)
            if res["signed_status"] != 0:
                print("row %5d  FAIL status=%d stage=0x%x debug=%r"
                      % (row, res["signed_status"], res["stage"], res["debug"]))
                failures.append((row, "status %d" % res["signed_status"]))
                if not args.keep_going:
                    raise RunnerError("aborting on first failure (use --keep-going)")
                continue
            saved.append(save_page(dev, res, row, length, outdir))
        except (hw.HwemulError, RunnerError) as exc:
            print("row %5d  ERROR %s" % (row, exc))
            failures.append((row, str(exc)))
            if not args.keep_going:
                raise
    elapsed = time.monotonic() - t0
    print("")
    print("summary: %d/%d pages saved in %.1f s, %d failure(s)"
          % (len(saved), total, elapsed, len(failures)))
    if failures:
        for row, why in failures[:20]:
            print("  failed row %d: %s" % (row, why))
        if len(failures) > 20:
            print("  ... %d more" % (len(failures) - 20))
        return 3
    return 0


def dry_run(args) -> int:
    print("dry-run: no USB access (device stays untouched)")
    op = OP_BY_NAME[args.op]
    if args.selftest:
        path = resolve_smoke(args.payload)
    elif args.payload:
        path = Path(args.payload)
    elif args.use_loaded_payload:
        path = None
    else:
        raise RunnerError("--payload or --use-loaded-payload is required for --dry-run "
                          "(unless --selftest)")
    data = path.read_bytes() if path is not None and path.is_file() else b""
    if data:
        if len(data) > CODE_LIMIT:
            raise RunnerError("payload is %d bytes, ABI code limit is %d"
                              % (len(data), CODE_LIMIT))
        print("payload %s: %d bytes, sha256 %s"
              % (path, len(data), sha256_bytes(data)))
    elif path is None:
        print("payload: --use-loaded-payload, assuming a payload is already at 0x%04x"
              % PAYLOAD_BASE)
    else:
        raise RunnerError("payload not found: %s" % path)
    if args.selftest:
        print("smoke plan: CALL 0x%05x, expect RESULT magic=0x%08x stage=0x11 "
              "status=0 extra=0xC0FFEE00, debug='SMOKE OK'"
              % (PAYLOAD_BASE, RESULT_MAGIC))
        print("  assert 0x13C00=0x52455331 0x13C04=0x11 0x13C08=0 0x13C0C=0xC0FFEE00 "
              "0x7C60='SMOKE OK' (no NAND access)")
        return 0
    length = args.length if args.length is not None else DEFAULT_LENGTH[op]
    if op in (OP_PAGE, OP_OOB):
        first, last = _page_rows(args)
        rows = "%d..%d (%d calls)" % (first, last, last - first + 1)
    else:
        rows = "single call (row ignored)" if op == OP_ID else "single call"
    ctrl = build_control(op, 0, args.column, length, args.flags)
    print("op %d (%s), rows %s, column=%d, length=%d, flags=0x%x"
          % (op, OP_NAMES[op], rows, args.column, length, args.flags))
    print("CONTROL @0x%05x: %s" % (CONTROL_BASE,
          " ".join("%08x" % v for v in struct.unpack("<8I", ctrl))))
    if op in (OP_PAGE, OP_OOB):
        print("data read @0x%04x, files %s/page_%%05d.bin"
              % (DATA_BASE, Path(args.outdir)))
    print("call timeout %d ms (min %d), result poll %d ms"
          % (args.call_timeout_ms, hw.CALL_MIN_TIMEOUT_MS, args.poll_ms))
    return 0


def resolve_smoke(explicit: str | None) -> Path:
    if explicit:
        p = Path(explicit)
        if p.is_file():
            return p
        raise RunnerError("--payload %s not found" % p)
    for cand in SMOKE_CANDIDATES:
        if cand.is_file():
            return cand
    raise RunnerError(
        "smoke payload not built. Run:\n"
        "  python build/build_payload.py --selftest\n"
        "expected one of: " + ", ".join(str(c) for c in SMOKE_CANDIDATES))


def selftest(dev, args) -> int:
    print("== hardware selftest: build/smoke.c payload")
    verify_device(dev)
    path = resolve_smoke(args.payload)
    data = load_payload(dev, path)
    dev.write(RESULT_BASE, b"\0" * 0x100)
    result = dev.call(PAYLOAD_BASE, timeout_ms=args.call_timeout_ms)
    print("CALL 0x%04x: elapsed %.1f ms, executed=%s, timed_out=%s"
          % (PAYLOAD_BASE, result.elapsed_ms, result.executed, result.timed_out))
    warn_slow(result)
    res = poll_result(dev, args.poll_ms)
    print_result(res, show_regs=False)

    checks = [
        ("RESULT magic", res["magic"] == RESULT_MAGIC,
         "0x%08x" % res["magic"]),
        ("stage 0x11", res["stage"] == 0x11, "0x%x" % res["stage"]),
        ("status 0", res["signed_status"] == 0, str(res["signed_status"])),
        ("extra 0xC0FFEE00", res["extra"] == 0xC0FFEE00, "0x%08x" % res["extra"]),
        ("debug 'SMOKE OK'", res["debug"].startswith("SMOKE OK"), repr(res["debug"])),
        ("payload at 0x10000", dev.read(PAYLOAD_BASE, min(4, len(data))) == data[:4],
         "first bytes match image"),
    ]
    ok = True
    print("")
    for name, cond, detail in checks:
        print("  %-4s %-22s %s" % ("PASS" if cond else "FAIL", name, detail))
        ok = ok and cond
    print("")
    print("SELFTEST %s" % ("PASS" if ok else "FAIL"))
    return 0 if ok else 4


def build_parser() -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(
        description="Run the hwemul NAND payload per docs/payload-abi.md "
                    "(read-only; the payload never programs/erases NAND).",
        formatter_class=argparse.ArgumentDefaultsHelpFormatter,
        epilog="addresses follow docs/payload-abi.md: payload 0x10000, "
               "CONTROL 0x13F00, RESULT 0x13C00, data 0x13000",
    )
    ap.add_argument("--op", choices=["diag", "id", "page", "oob"], default="diag",
                    help="payload operation (diag=0, id=1, page=2, oob=3)")
    ap.add_argument("--row", type=lambda s: int(s, 0), default=None,
                    help="NAND row/page number")
    ap.add_argument("--pages", default=None, help="row range for op=page/oob: A-B or N")
    ap.add_argument("--column", type=lambda s: int(s, 0), default=0,
                    help="byte offset inside page")
    ap.add_argument("--length", type=lambda s: int(s, 0), default=None,
                    help="bytes to read (defaults: page 2112, id 8, oob 64, diag 0)")
    ap.add_argument("--flags", type=lambda s: int(s, 0), default=1,
                    help="CONTROL flags; bit0=raw NAND bytes, no ECC fixup")
    ap.add_argument("--payload", default=None,
                    help="payload .bin (written to 0x10000 and read back when given)")
    ap.add_argument("--use-loaded-payload", action="store_true",
                    help="do not write a payload; CALL whatever is already at 0x10000")
    ap.add_argument("--outdir", default=str(ROOT / "dumps"),
                    help="directory for page_%%05d.bin")
    ap.add_argument("--call-timeout-ms", type=int, default=3000,
                    help="CALL host timeout; must be >= 3000")
    ap.add_argument("--poll-ms", type=int, default=2000,
                    help="RESULT poll window after CALL")
    ap.add_argument("--keep-going", action="store_true",
                    help="continue to the next row after a failure")
    ap.add_argument("--selftest", action="store_true",
                    help="run build/smoke.bin and assert the ABI result block")
    ap.add_argument("--dry-run", action="store_true",
                    help="validate inputs and print the plan without touching USB")
    ap.add_argument("--timeout-ms", type=int, default=hw.DEFAULT_TIMEOUT_MS,
                    help="memory transfer timeout in ms")
    ap.add_argument("--retries", type=int, default=3, help="memory transfer retries")
    ap.add_argument("--verbose", action="store_true", help="extra diagnostics")
    return ap


def main(argv: list) -> int:
    ap = build_parser()
    args = ap.parse_args(argv)
    op = {"diag": OP_DIAG, "id": OP_ID, "page": OP_PAGE, "oob": OP_OOB}[args.op]
    if args.call_timeout_ms < hw.CALL_MIN_TIMEOUT_MS:
        print("ERROR: --call-timeout-ms must be >= %d (hwemul CALL hardware limit)"
              % hw.CALL_MIN_TIMEOUT_MS, file=sys.stderr)
        return 2
    if args.length is not None and args.length < 0:
        print("ERROR: --length must be >= 0", file=sys.stderr)
        return 2
    if args.flags & ~0x1:
        print("WARNING: CONTROL flags 0x%x has bits outside ABI bit0" % args.flags,
              file=sys.stderr)

    try:
        if args.dry_run:
            return dry_run(args)

        with hw.HwemulDevice(args.timeout_ms, args.retries, args.verbose) as dev:
            if args.selftest:
                return selftest(dev, args)
            verify_device(dev)
            if args.payload:
                load_payload(dev, Path(args.payload))
            elif args.use_loaded_payload:
                print("WARNING: --use-loaded-payload: calling whatever is at 0x%04x "
                      "(no read-back verification)" % PAYLOAD_BASE)
            else:
                raise RunnerError("--payload is required unless --use-loaded-payload, "
                                  "--selftest or --dry-run")
            if op == OP_DIAG:
                return op_diag(dev, args)
            if op == OP_ID:
                return op_id(dev, args)
            return op_pages(dev, args, op)
    except hw.CallHangError as exc:
        print("ERROR: %s" % exc, file=sys.stderr)
        return 1
    except hw.DeviceNotFound as exc:
        print("ERROR: %s" % exc, file=sys.stderr)
        return 2
    except hw.HwemulError as exc:
        print("ERROR: %s" % exc, file=sys.stderr)
        return 1
    except RunnerError as exc:
        print("ERROR: %s" % exc, file=sys.stderr)
        return 3
    except KeyboardInterrupt:
        print("interrupted", file=sys.stderr)
        return 130


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))