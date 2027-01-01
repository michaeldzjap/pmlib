#!/usr/bin/env python3

import argparse
import re
from pathlib import Path

CMAKE_FILE = Path("CMakeLists.txt")
VERSION_PATTERN = re.compile(
    r"(project\s*\([^\)]*?\bVERSION\s+)(\d+)\.(\d+)\.(\d+)",
    re.IGNORECASE | re.DOTALL,
)

def parse_version(content: str) -> re.Match[str]:
    match = VERSION_PATTERN.search(content)

    if not match:
        raise RuntimeError(f"Could not find project(... VERSION X.Y.Z) in {CMAKE_FILE}")

    return match

def get_version() -> str:
    content = CMAKE_FILE.read_text(encoding="utf-8")
    match = parse_version(content)

    return f"{match.group(2)}.{match.group(3)}.{match.group(4)}"

def bump_version(bump_type: str, dry_run: bool = False) -> str:
    content = CMAKE_FILE.read_text(encoding="utf-8")
    match = parse_version(content)
    major, minor, patch = map(int, match.groups()[1:])

    if bump_type == "major":
        major, minor, patch = major + 1, 0, 0
    elif bump_type == "minor":
        minor, patch = minor + 1, 0
    elif bump_type == "patch":
        patch += 1

    new_version = f"{major}.{minor}.{patch}"

    if not dry_run:
        updated = content[: match.start(2)] + new_version + content[match.end(4) :]

        CMAKE_FILE.write_text(updated, encoding="utf-8")

    return new_version

def main() -> None:
    parser = argparse.ArgumentParser(description="Read or bump CMake project version.")
    subparsers = parser.add_subparsers(dest="command", required=True)

    subparsers.add_parser("get", help="Print the current version")

    bump_parser = subparsers.add_parser("bump", help="Bump the version in CMakeLists.txt")

    bump_parser.add_argument("type", choices=["major", "minor", "patch"])
    bump_parser.add_argument("--dry-run", action="store_true", help="Print the next version without modifying CMakeLists.txt")

    args = parser.parse_args()

    if args.command == "get":
        print(get_version())
    elif args.command == "bump":
        print(bump_version(args.type, dry_run=args.dry_run))

if __name__ == "__main__":
    main()
