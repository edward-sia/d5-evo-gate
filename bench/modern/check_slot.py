"""Check the padded binary against both app slots in the generated table."""

from pathlib import Path
from struct import unpack_from

Import("env")


def check_slot(source, target, env):
    image = Path(target[0].get_abspath())
    table = (image.parent / "partitions.bin").read_bytes()
    slots = []
    for pos in range(0, len(table), 32):
        magic, kind, subtype, _, size = unpack_from("<HBBII", table, pos)
        if magic != 0x50AA:
            break
        if kind == 0 and subtype in (0x10, 0x11):
            slots.append(size)
    if len(slots) != 2:
        raise ValueError("Expected both OTA slots")
    size = image.stat().st_size
    remaining = min(slots) - size
    print(f"Application image: {size} bytes, {remaining} bytes left in smaller build slot")
    return int(remaining < 0)


env.Depends("$BUILD_DIR/${PROGNAME}.bin", "$BUILD_DIR/partitions.bin")
env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", check_slot)
