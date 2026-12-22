#!/usr/bin/env python3
"""Flag new code that may store data outside the portable folder.

Run after merging upstream:
    python3 scripts/check_portable_storage.py            report new lines
    python3 scripts/check_portable_storage.py --update   accept them after review

Compares every Windows storage call in the desktop sources with the reviewed
list in portable_storage_baseline.txt. Line numbers are ignored, so moved code
is not reported.
"""
import collections
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
BASELINE = pathlib.Path(__file__).with_name("portable_storage_baseline.txt")
FOLDERS = ("apps/desktop/src", "libs", "apps/desktop/resources/windows")
SUFFIXES = {".cpp", ".h", ".hpp", ".cc", ".c", ".ps1"}
SKIP = ("/platform/linux/", "/platform/macos/", "/tests/")
PATTERN = re.compile(
    r"\bReg(?:CreateKey|SetValue|SetKeyValue)\w*\s*\(|\bCredWrite\w*\s*\("
    r"|\bCryptProtectData\s*\(|\bSHGet(?:KnownFolderPath|FolderPath|SpecialFolder)\w*\s*\("
    r"|\bFOLDERID_\w+|\bCSIDL_\w+|\bGetTempPath\w*\s*\(|\btemp_directory_path\s*\("
    r"|\"(?:LOCAL)?APPDATA\"|\"USERPROFILE\"|\"ProgramData\"|\bSDL_GetPrefPath\s*\("
    r"|\bCreateService\w*\s*\(|\bRegisterTaskDefinition\s*\(|\bRegisterTask\s*\("
    r"|\bplatform::Get(?:Config|Cache|Log)Path\s*\(|\bCreateSubKey\s*\(|\bSet-ItemProperty\b")


def scan():
    found = collections.Counter()
    for folder in FOLDERS:
        for path in sorted((ROOT / folder).rglob("*")):
            name = path.relative_to(ROOT).as_posix()
            if path.suffix not in SUFFIXES or any(part in f"/{name}" for part in SKIP):
                continue
            for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
                code = " ".join(line.split())
                if PATTERN.search(code) and not code.startswith("//"):
                    found[f"{name}: {code}"] += 1
    return found


def main():
    current = scan()
    if not current:
        sys.exit("No storage calls found. The source layout changed; update FOLDERS.")
    if "--update" in sys.argv[1:]:
        BASELINE.write_text("".join(f"{line}\n" for line in sorted(current.elements())), encoding="utf-8")
        print(f"Recorded {sum(current.values())} reviewed lines.")
        return
    known = collections.Counter(BASELINE.read_text(encoding="utf-8").splitlines())
    new = current - known
    for line in sorted(new.elements()):
        print(f"NEW  {line}")
    if new:
        sys.exit("\nCheck that the portable build keeps this data in its folder, then run with --update.")
    print(f"No new storage calls ({sum(current.values())} reviewed).")


if __name__ == "__main__":
    main()
