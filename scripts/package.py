"""Merge the exact flash inputs from PlatformIO's esptool upload configuration."""

import hashlib
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

Import("env")


def merge_firmware(target, source, env):
    # UPLOADERFLAGS and FLASH_EXTRA_IMAGES are populated by the ESP32
    # platform builder and used by its verbose write_flash command.
    upload = [env.subst(flag) for flag in env["UPLOADERFLAGS"]]
    if "write_flash" not in upload:
        raise ValueError("Packaging requires PlatformIO's esptool upload protocol")

    chip = upload[upload.index("--chip") + 1]
    flash_size = upload[upload.index("--flash_size") + 1]
    size_match = re.fullmatch(r"(\d+)(KB|MB)", flash_size)
    if not size_match:
        raise ValueError(f"Expected a fixed upload flash size, got {flash_size}")
    capacity = int(size_match[1]) * (1024 if size_match[2] == "KB" else 1024**2)

    command = [env.subst("$PYTHONEXE"), env.subst("$UPLOADER"), "--chip", chip, "merge_bin"]
    for option in ("--flash_mode", "--flash_freq", "--flash_size"):
        command.extend([option, upload[upload.index(option) + 1]])

    images = [(offset, env.subst(path)) for offset, path in env["FLASH_EXTRA_IMAGES"]]
    images.append((env.subst("$ESP32_APP_OFFSET"), source[0].get_abspath()))
    images.sort(key=lambda image: int(image[0], 0))
    if int(images[0][0], 0) != 0:
        raise ValueError("Expected the first flash image at offset 0 for a merged image")

    dist = Path(env.subst("$PROJECT_DIR")) / "dist"
    dist.mkdir(exist_ok=True)
    image_name = "cardputer-gpx-logger-merged.bin"
    with TemporaryDirectory(dir=dist) as temp_dir:
        merged = Path(temp_dir) / image_name
        checksum = Path(temp_dir) / "SHA256SUMS"
        command.extend(["-o", str(merged)])
        for offset, filename in images:
            command.extend([offset, filename])
        print(subprocess.list2cmdline(command), flush=True)
        subprocess.run(command, check=True)

        data = merged.read_bytes()
        if data[:1] != b"\xe9":
            raise ValueError("Merged image has an invalid ESP image magic byte")
        if len(data) > capacity:
            raise ValueError(f"Merged image is {len(data)} bytes, exceeding {flash_size}")

        digest = hashlib.sha256(data).hexdigest()
        checksum.write_text(f"{digest}  {image_name}\n", encoding="ascii")
        merged.replace(dist / image_name)
        checksum.replace(dist / checksum.name)
    print(f"Packaged {len(data)} bytes in {dist / image_name}")


env.AddCustomTarget(
    name="package",
    dependencies="$BUILD_DIR/${PROGNAME}.bin",
    actions=env.VerboseAction(merge_firmware, "Merging firmware and writing SHA256SUMS"),
    title="Package merged firmware",
)
