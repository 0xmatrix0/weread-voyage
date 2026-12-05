#!/usr/bin/env python3
"""Validate and package the installable KUAL extension."""

from __future__ import annotations

import argparse
from html.parser import HTMLParser
import json
from pathlib import Path, PurePosixPath
import shlex
import stat
import struct
import subprocess
import tempfile
from urllib.parse import urlsplit
from xml.etree import ElementTree
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo


ROOT = Path(__file__).resolve().parents[1]
EXTENSION = ROOT / "extensions/weread-voyage"
PREFIX = "extensions/weread-voyage/"
APP_ID = "com.github.wereadvoyage.reader"
DEFAULT_OUTPUT = ROOT / "dist/weread-voyage-preview.zip"
REQUIRED_FILES = (
    "config.xml",
    "menu.json",
    "bin/common.sh",
    "bin/launch.sh",
    "bin/exit.sh",
    "bin/supervisor.sh",
    "bin/watchdog.sh",
    "bin/power-exit.sh",
    "bin/quick-settings.sh",
    "bin/uninstall.sh",
    "input/pagepress.sh",
    "native/weread-host",
    "waf/config.xml",
    "waf/header.html",
    "waf/error.html",
    "waf/index.html",
    "waf/reader-adapter.js",
)
PAYLOAD_DIRS = ("bin", "input", "native", "waf")
DEV_NAMES = {"__pycache__", "tests", "node_modules"}
DEV_SUFFIXES = {".a", ".log", ".new", ".o", ".pyc", ".pyo", ".swp", ".tmp", ".zip"}
MENU_ACTIONS = {
    ("bin/launch.sh", "normal"),
    ("bin/launch.sh", "no-framework"),
    ("bin/exit.sh",),
}


class PackageError(Exception):
    pass


def collect_files(extension: Path) -> dict[str, Path]:
    files = {}
    if not (extension / "native/weread-host").is_file():
        raise PackageError("Missing ARM host. Install Zig and run sh native/build.sh to rebuild it")
    for path in [extension / name for name in ("config.xml", "menu.json")]:
        if path.is_symlink() or not path.is_file():
            raise PackageError(f"Missing regular file: {path}")
        files[path.name] = path

    for directory in PAYLOAD_DIRS:
        base = extension / directory
        if base.is_symlink() or not base.is_dir():
            raise PackageError(f"Missing directory: {base}")
        for path in base.rglob("*"):
            relative = path.relative_to(extension)
            if any(part.startswith(".") or part in DEV_NAMES for part in relative.parts):
                continue
            if path.suffix in DEV_SUFFIXES:
                continue
            if path.is_symlink():
                raise PackageError(f"Symlinks are unsupported: {path}")
            if path.is_dir():
                continue
            if not path.is_file():
                raise PackageError(f"Unsupported file type: {path}")
            files[relative.as_posix()] = path

    for name in REQUIRED_FILES:
        if name not in files:
            raise PackageError(f"Missing payload file: {name}")
    return dict(sorted(files.items()))


def read_xml(path: Path) -> ElementTree.Element:
    try:
        return ElementTree.parse(path).getroot()
    except ElementTree.ParseError as error:
        raise PackageError(f"Invalid XML in {path}: {error}") from error


def check_menu(files: dict[str, Path]) -> None:
    config = read_xml(files["config.xml"])
    menu_path = config.find("./menus/menu")
    if (
        config.tag != "extension"
        or menu_path is None
        or menu_path.get("type") != "json"
        or (menu_path.text or "").strip() != "menu.json"
    ):
        raise PackageError("KUAL config.xml must point to menu.json")

    try:
        menu = json.loads(files["menu.json"].read_text(encoding="utf-8"))
    except ValueError as error:
        raise PackageError(f"Invalid menu.json: {error}") from error
    if not isinstance(menu, dict) or not isinstance(menu.get("items"), list):
        raise PackageError("KUAL menu.json must contain an items array")

    actions = set()
    items = menu["items"].copy()
    if not items:
        raise PackageError("KUAL menu contains no items")
    for item in items:
        if not isinstance(item, dict) or not isinstance(item.get("name"), str):
            raise PackageError("Each KUAL item must have a name")
        if "items" in item:
            if not isinstance(item["items"], list) or not item["items"]:
                raise PackageError("KUAL submenu must contain an items array")
            items.extend(item["items"])
            continue
        action = item.get("action")
        params = item.get("params", "")
        if not isinstance(action, str) or not isinstance(params, str):
            raise PackageError("KUAL action and params must be strings")
        try:
            command = tuple(shlex.split(action) + shlex.split(params))
        except ValueError as error:
            raise PackageError(f"Invalid KUAL action: {action}") from error
        if command:
            command = (PurePosixPath(command[0]).as_posix(), *command[1:])
        if not command or command[0] not in files or not command[0].startswith("bin/"):
            raise PackageError(f"Missing KUAL action script: {action}")
        if not files[command[0]].stat().st_mode & stat.S_IXUSR:
            raise PackageError(f"KUAL action is not executable: {action}")
        actions.add(command)
    if not MENU_ACTIONS <= actions:
        raise PackageError("KUAL menu must include both launch modes and the exit action")


class ResourceLinks(HTMLParser):
    def __init__(self) -> None:
        super().__init__()
        self.paths = []

    def handle_starttag(self, tag, attrs) -> None:
        attributes = dict(attrs)
        if tag in ("script", "img", "iframe") and attributes.get("src"):
            self.paths.append(attributes["src"])
        elif tag == "link" and attributes.get("href"):
            self.paths.append(attributes["href"])


def check_resource(source: str, base: PurePosixPath, files: dict[str, Path]) -> None:
    url = urlsplit(source)
    if url.scheme or url.netloc or not url.path:
        return
    relative = PurePosixPath(url.path)
    if ".." in relative.parts:
        raise PackageError(f"WAF resource is outside its directory: {source}")
    if relative.parts[:6] == ("/", "var", "local", "mesquite", "shared", "javascripts"):
        # The preinstalled Mesquite framework provides these scripts on-device.
        return
    if relative.is_absolute():
        raise PackageError(f"WAF resource is outside its directory: {source}")
    if (base / relative).as_posix() not in files:
        raise PackageError(f"Missing WAF resource: {base / relative}")


def check_waf(files: dict[str, Path]) -> None:
    config = read_xml(files["waf/config.xml"])
    content = next(
        (element for element in config.iter() if element.tag.split("}")[-1] == "content"),
        None,
    )
    if config.get("id") != APP_ID or content is None or content.get("src") != "index.html":
        raise PackageError(f"WAF config.xml must use {APP_ID} and index.html")

    for element in config.iter():
        if element.get("src"):
            check_resource(element.get("src"), PurePosixPath("waf"), files)
    for name, path in files.items():
        if name.startswith("waf/") and path.suffix == ".html":
            parser = ResourceLinks()
            parser.feed(path.read_text(encoding="utf-8"))
            check_base = PurePosixPath(name).parent
            for resource in parser.paths:
                check_resource(resource, check_base, files)


def check_scripts(files: dict[str, Path]) -> None:
    if f"APP_ID={APP_ID}" not in files["bin/common.sh"].read_text(encoding="utf-8").splitlines():
        raise PackageError(f"Launcher must use {APP_ID}")
    for name, path in files.items():
        if not name.startswith(("bin/", "input/")) or path.suffix != ".sh":
            continue
        if not path.stat().st_mode & stat.S_IXUSR:
            raise PackageError(f"Script is not executable: {name}")
        contents = path.read_bytes()
        if not contents.startswith(b"#!") or b"\r" in contents:
            raise PackageError(f"Script requires a shebang and Unix line endings: {name}")
        result = subprocess.run(["sh", "-n", str(path)], capture_output=True, text=True)
        if result.returncode:
            raise PackageError(f"Shell syntax error in {name}: {result.stderr.strip()}")


def check_native_host(path: Path) -> None:
    if not path.stat().st_mode & stat.S_IXUSR:
        raise PackageError("native/weread-host must be executable")
    binary = path.read_bytes()
    if len(binary) < 52 or not binary.startswith(b"\x7fELF\x01\x01\x01"):
        raise PackageError("native/weread-host must be a 32-bit little-endian ELF")
    elf_type, machine = struct.unpack_from("<HH", binary, 16)
    flags, = struct.unpack_from("<I", binary, 36)
    # ET_EXEC and ET_DYN (PIE), EM_ARM, EF_ARM_EABI_VER5.
    if elf_type not in (2, 3) or machine != 40 or flags & 0xFF000000 != 0x05000000:
        raise PackageError("native/weread-host must be an ARM EABI5 executable")
    # The float ABI mask covers EF_ARM_ABI_FLOAT_SOFT (0x200) and EF_ARM_ABI_FLOAT_HARD (0x400).
    if flags & 0x600 != 0x200:
        raise PackageError("native/weread-host must use the ARM soft-float ABI")
    program_offset, = struct.unpack_from("<I", binary, 28)
    header_size, program_size, program_count = struct.unpack_from("<HHH", binary, 40)
    program_end = program_offset + program_size * program_count
    if header_size != 52 or program_size != 32 or program_offset < 52 or program_end > len(binary):
        raise PackageError("native/weread-host contains invalid ELF program headers")
    executable_segment = False
    interpreter = None
    for offset in range(program_offset, program_end, program_size):
        kind, file_offset, _, _, file_size, memory_size, permissions, _ = struct.unpack_from(
            "<8I", binary, offset
        )
        # PT_LOAD with PF_X, and PT_INTERP for the dynamic loader.
        if kind == 1 and permissions & 1 and 0 < file_size <= memory_size:
            if file_offset + file_size <= len(binary):
                executable_segment = True
        if kind == 3:
            if interpreter is not None or file_offset + file_size > len(binary):
                raise PackageError("native/weread-host contains invalid ELF interpreter headers")
            interpreter = binary[file_offset:file_offset + file_size]
    if not executable_segment:
        raise PackageError("native/weread-host must contain an executable ELF segment")
    if interpreter != b"/lib/ld-linux.so.3\x00":
        raise PackageError("native/weread-host must use /lib/ld-linux.so.3")


def validate(extension: Path) -> dict[str, Path]:
    files = collect_files(extension)
    check_menu(files)
    check_waf(files)
    check_scripts(files)
    check_native_host(files["native/weread-host"])
    return files


def zip_mode(path: Path) -> int:
    permissions = 0o755 if path.stat().st_mode & stat.S_IXUSR else 0o644
    return stat.S_IFREG | permissions


def verify_archive(archive_path: Path, files: dict[str, Path]) -> None:
    with ZipFile(archive_path) as archive:
        expected = [PREFIX + name for name in files]
        if archive.namelist() != expected or archive.testzip():
            raise PackageError("Invalid ZIP contents")
        for name, path in files.items():
            entry = archive.getinfo(PREFIX + name)
            if entry.create_system != 3 or entry.external_attr >> 16 != zip_mode(path):
                raise PackageError(f"Invalid ZIP permission: {entry.filename}")


def build_archive(output: Path, files: dict[str, Path]) -> None:
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as temporary:
        archive_path = Path(temporary) / output.name
        with ZipFile(archive_path, "w") as archive:
            for name, path in files.items():
                info = ZipInfo(PREFIX + name, date_time=(1980, 1, 1, 0, 0, 0))
                info.create_system = 3  # Unix permission bits
                info.external_attr = zip_mode(path) << 16
                archive.writestr(info, path.read_bytes(), ZIP_DEFLATED, compresslevel=9)
        verify_archive(archive_path, files)
        archive_path.replace(output)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="validate without creating a ZIP")
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT, help="destination ZIP path")
    args = parser.parse_args()
    try:
        files = validate(EXTENSION)
        if args.check:
            print(f"Validated {len(files)} payload files.")
            return
        if EXTENSION in args.output.resolve().parents:
            raise PackageError("ZIP output must be outside the extension directory")
        build_archive(args.output, files)
    except (PackageError, OSError) as error:
        parser.exit(1, f"Packaging failed: {error}\n")
    print(f"Created {args.output} ({len(files)} payload files).")


if __name__ == "__main__":
    main()
