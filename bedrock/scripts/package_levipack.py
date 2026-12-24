import argparse
import json
import re
import sys
import zipfile
from pathlib import Path

VALUE_PATTERN = re.compile(
    r'^\s*inline\s+constexpr\s+std::string_view\s+(Name|Author|Description|Version)\s*=\s*"((?:\\.|[^"\\])*)";\s*$'
)
MULTILINE_DECL = re.compile(
    r'inline\s+constexpr\s+std::string_view\s+(Name|Author|Description|Version)\s*=\s*((?:"(?:\\.|[^"\\])*"\s*)+);',
    re.MULTILINE,
)
STRING_LITERAL = re.compile(r'"((?:\\.|[^"\\])*)"')
REQUIRED_VALUES = ("Name", "Author", "Description", "Version")


def parse_version(path: Path) -> dict[str, str]:
    text = path.read_text(encoding="utf-8")
    values: dict[str, str] = {}
    for match in MULTILINE_DECL.finditer(text):
        key = match.group(1)
        combined = "".join(
            bytes(m.group(1), "utf-8").decode("unicode_escape")
            for m in STRING_LITERAL.finditer(match.group(2))
        )
        values[key] = combined

    missing = [name for name in REQUIRED_VALUES if not values.get(name)]
    if missing:
        raise ValueError("Missing version metadata: " + ", ".join(missing))
    return values


def build_manifest(values: dict[str, str], description_suffix: str = "") -> dict[str, object]:
    desc = values["Description"] + description_suffix
    return {
        "type": "preload-native",
        "name": values["Name"],
        "author": values["Author"],
        "description": desc,
        "version": values["Version"],
        "entry": "libDripSounds.so",
        "icon": "icon.png",
        "overwrite_files": ["icon.png"],
        "overwrite_folders": [
            "resources/waterdripsound",
        ],
    }


def write_package(
    library: Path,
    assets_dir: Path,
    version_header: Path,
    output: Path,
    description_suffix: str = "",
) -> None:
    icon = assets_dir / "icon.png"
    if not library.is_file():
        raise FileNotFoundError(f"Library not found: {library}")
    if not icon.is_file():
        raise FileNotFoundError(f"Icon not found: {icon}")

    resource_folders = ("waterdripsound",)
    for folder in resource_folders:
        if not (assets_dir / folder).is_dir():
            raise FileNotFoundError(f"Resource folder not found: {assets_dir / folder}")

    manifest = build_manifest(parse_version(version_header), description_suffix=description_suffix)
    output.parent.mkdir(parents=True, exist_ok=True)
    if output.exists():
        output.unlink()

    manifest_bytes = (json.dumps(manifest, indent=2, ensure_ascii=False) + "\n").encode("utf-8")
    expected_entries: dict[str, int] = {}

    with zipfile.ZipFile(output, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
        archive.writestr("manifest.json", manifest_bytes)
        expected_entries["manifest.json"] = len(manifest_bytes)

        archive.write(library, "libDripSounds.so")
        expected_entries["libDripSounds.so"] = library.stat().st_size

        archive.write(icon, "icon.png")
        expected_entries["icon.png"] = icon.stat().st_size

        for folder in resource_folders:
            base = assets_dir / folder
            for file_path in sorted(base.rglob("*")):
                if not file_path.is_file():
                    continue
                rel = file_path.relative_to(assets_dir).as_posix()
                arc_name = f"resources/{rel}"
                archive.write(file_path, arc_name)
                expected_entries[arc_name] = file_path.stat().st_size

    with zipfile.ZipFile(output, "r") as archive:
        names = set(archive.namelist())
        if names != set(expected_entries):
            raise RuntimeError("Archive entry mismatch")
        if json.loads(archive.read("manifest.json")) != manifest:
            raise RuntimeError("Manifest verification failed")
        for arc_name, size in expected_entries.items():
            if archive.getinfo(arc_name).file_size != size:
                raise RuntimeError(f"Size verification failed for {arc_name}")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--library", required=True, type=Path)
    parser.add_argument("--assets-dir", required=True, type=Path)
    parser.add_argument("--version-header", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--description-suffix", default="", type=str)
    parser.add_argument("--bedrock-tag", default="", type=str)
    args = parser.parse_args()
    suffix = args.description_suffix
    if not suffix and args.bedrock_tag:
        suffix = f" (Bedrock {args.bedrock_tag})"
    try:
        write_package(
            args.library.resolve(),
            args.assets_dir.resolve(),
            args.version_header.resolve(),
            args.output.resolve(),
            description_suffix=suffix,
        )
    except Exception as error:
        print(error, file=sys.stderr)
        return 1
    print(args.output.resolve())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
