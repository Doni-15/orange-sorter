"""Compare ESP application segments and isolate the ELF digest embedded in the BIN."""
import hashlib
from pathlib import Path
from struct import unpack_from
import sys


def decode(elf, binary):
    data = binary.read_bytes()
    assert data[0] == 0xE9
    assert unpack_from("<I", data, 0x20)[0] == 0xABCD5432
    elf_sha = hashlib.sha256(elf.read_bytes()).digest()
    assert data[0xB0:0xD0] == elf_sha
    segments = {}
    offset = 24
    for index in range(data[1]):
        address, length = unpack_from("<II", data, offset)
        chunk = data[offset + 8:offset + 8 + length]
        if index == 0:
            chunk = chunk[:0x90] + bytes(32) + chunk[0xB0:]
        assert (index, address) not in segments
        segments[(index, address)] = chunk
        offset += 8 + length
    return (data[:24], segments)


def main(arguments):
    archive, first_build, second_build = map(Path, arguments)
    unexplained = 0
    for env in ("esp32doit-devkit-v1", "hardware_diagnostics", "timing_10a", "timing_14_blynk"):
        a = archive / env
        baseline = decode(a / "firmware.elf", a / "firmware.bin")
        print(env)
        for label, root in (("isolated package path", first_build), ("installed package path", second_build)):
            b = root / env
            current = decode(b / "firmware.elf", b / "firmware.bin")
            different = sorted(k for k in baseline[1] | current[1] if baseline[1].get(k) != current[1].get(k))
            print(f"  {label}: header_equal={baseline[0] == current[0]} differing_segments={len(different)}")
            for idx, addr in different:
                left, right = baseline[1].get((idx, addr), b""), current[1].get((idx, addr), b"")
                print(f"    {idx}@{addr:#x}: archive={len(left)} fresh={len(right)}")
            if label == "installed package path" and (different or baseline[0] != current[0]):
                unexplained += 1
    print(f"Residual differences after restoring package paths and zeroing embedded ELF digest: {unexplained}/4")
    raise SystemExit(bool(unexplained))


if __name__ == "__main__":
    main(sys.argv[1:])
