# Puts each build in its own app slot on upload. Bay Mud (and the bring-up builds) go in
# factory, Workshop Cardputer in ota_0, so both can be on the board at once
# (docs/cards.md, "Two firmwares on one board").
#
# platformio.ini picks the slot with `custom_app_slot`. PlatformIO's own rule sends every
# build to ota_0 as soon as the table has one, so the upload command is given its own
# offset instead.
#
# Uploading also writes otadata, which says which slot boots. A factory upload writes it
# blank, so Bay Mud starts; an ota_0 upload writes it pointing at ota_0, so Workshop
# Cardputer starts. Either way the other slot, nvs and storage are left as they are.
import binascii
import os
import struct

Import("env")  # noqa: F821 (SCons)

SECTOR = 0x1000


def parse_size(text):
    text = text.strip()
    if text.lower().startswith("0x"):
        return int(text, 16)
    if text[-1].upper() in "KM":
        return int(text[:-1]) * (1024 if text[-1].upper() == "K" else 1024 * 1024)
    return int(text)


def partitions(csv_path):
    found = {}
    with open(csv_path) as fp:
        for line in fp:
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            fields = [f.strip() for f in line.split(",")]
            if len(fields) >= 5:
                found[fields[0]] = (parse_size(fields[3]), parse_size(fields[4]))
    return found


def otadata_for_ota0(size):
    # Two copies of esp_ota_select_entry_t, a sector each: ota_seq, seq_label[20],
    # ota_state, crc. Sequence 1 boots ota_0. The CRC is over ota_seq alone, worked out as
    # ESP-IDF's otatool.py does.
    seq = struct.pack("<I", 1)
    crc = binascii.crc32(seq, 0xFFFFFFFF) & 0xFFFFFFFF
    entry = seq + b"\xff" * 20 + b"\xff" * 4 + struct.pack("<I", crc)
    data = bytearray(b"\xff" * size)
    data[0 : len(entry)] = entry
    return bytes(data)


slot = env.GetProjectOption("custom_app_slot", "factory")
table = partitions(env.subst("$PARTITIONS_TABLE_CSV"))
if slot not in table:
    raise SystemExit("upload_slot.py: no partition named %s in the table" % slot)
if "otadata" not in table:
    raise SystemExit("upload_slot.py: the table has no otadata")

env.Replace(BAYMUD_APP_OFFSET=hex(table[slot][0]))
command = env.get("UPLOADCMD", "")
if "$ESP32_APP_OFFSET" not in command:
    raise SystemExit("upload_slot.py: unexpected upload command: %s" % command)
env.Replace(UPLOADCMD=command.replace("$ESP32_APP_OFFSET", "$BAYMUD_APP_OFFSET"))

if slot == "ota_0":
    otadata_offset, otadata_size = table["otadata"]
    build_dir = env.subst("$BUILD_DIR")
    os.makedirs(build_dir, exist_ok=True)
    image = os.path.join(build_dir, "ota_data_ota0.bin")
    with open(image, "wb") as fp:
        fp.write(otadata_for_ota0(otadata_size))
    flags = list(env["UPLOADERFLAGS"])
    replaced = False
    for i in range(len(flags) - 1):
        offset = flags[i]
        if isinstance(offset, str) and offset.lower().startswith("0x") \
                and int(offset, 16) == otadata_offset:
            flags[i + 1] = image
            replaced = True
    if not replaced:
        raise SystemExit("upload_slot.py: otadata isn't among the images to upload")
    env.Replace(UPLOADERFLAGS=flags)
