#!/usr/bin/env python3
"""
decode_ir_raw.py — decode a rawIRTimings array printed by IRremote's ReceiveDump into bytes.

Usage:
  python3 decode_ir_raw.py dump.txt              # LSB-first protocols such as Panasonic (default)
  python3 decode_ir_raw.py dump.txt --msb        # MSB-first protocols such as Coolix
  python3 decode_ir_raw.py dump.txt --panasonic  # also verify the Panasonic AC checksum

Paste `uint16_t rawIRTimings[...] = {3480,1670, 480,370, ...};` into dump.txt,
either the whole line or just the numbers; only the integers are used.
Note: if you paste the variant that includes the leading gap (a large first value), remove it.

Decoding rules:
  mark  > HDR_MARK_US          -> section header, skipped
  space > GAP_US               -> gap between sections, starts the next section
  other space > ONE_THRESH_US  -> bit 1, otherwise bit 0
"""
import argparse
import re
import sys

HDR_MARK_US = 2000
GAP_US = 5000
ONE_THRESH_US = 900


def parse_timings(text):
    body = text.split("=", 1)[1] if "=" in text and "{" in text else text
    return [abs(int(x)) for x in re.findall(r"-?\d+", body)]


def split_sections(raw):
    sections, cur, i = [], [], 0
    while i < len(raw):
        mark = raw[i]
        space = raw[i + 1] if i + 1 < len(raw) else None
        if mark > HDR_MARK_US:            # header
            cur = []
            i += 2
            continue
        if space is None:                 # final mark
            sections.append(cur)
            break
        if space > GAP_US:                # inter-section gap
            sections.append(cur)
            cur = []
            i += 2
            continue
        cur.append(1 if space > ONE_THRESH_US else 0)
        i += 2
    return [s for s in sections if s]


def bits_to_bytes(bits, msb_first):
    out = []
    for b in range(0, len(bits) - len(bits) % 8, 8):
        chunk = bits[b:b + 8]
        if msb_first:
            out.append(sum(bit << (7 - k) for k, bit in enumerate(chunk)))
        else:
            out.append(sum(bit << k for k, bit in enumerate(chunk)))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("file", help="text file containing rawIRTimings, or '-' for stdin")
    ap.add_argument("--msb", action="store_true", help="interpret each byte MSB-first (Coolix)")
    ap.add_argument("--panasonic", action="store_true",
                    help="verify the Panasonic AC checksum (IRremoteESP8266: sum + 0xF4)")
    a = ap.parse_args()

    text = sys.stdin.read() if a.file == "-" else open(a.file, encoding="utf-8").read()
    raw = parse_timings(text)
    sections = split_sections(raw)

    print(f"timings: {len(raw)}  sections: {len(sections)}")
    state = []
    for n, sec in enumerate(sections, 1):
        data = bits_to_bytes(sec, a.msb)
        state += data
        tail = "" if len(sec) % 8 == 0 else f"  (+{len(sec) % 8} trailing bits)"
        print(f"section {n}: {len(sec)} bits{tail}")
        print("  " + " ".join(f"{x:02X}" for x in data))

    print(f"total {len(state)} bytes:")
    print("  {" + ", ".join(f"0x{x:02X}" for x in state) + "}")

    if a.panasonic:
        if len(state) < 2:
            print("checksum: not enough data")
            return
        calc = (0xF4 + sum(state[:-1])) & 0xFF
        ok = "OK" if calc == state[-1] else "MISMATCH"
        print(f"panasonic checksum: calc=0x{calc:02X} stored=0x{state[-1]:02X} -> {ok}")


if __name__ == "__main__":
    main()
