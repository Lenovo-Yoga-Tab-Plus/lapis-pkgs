"""Select current outputs from the build cache and verify the signing input."""
import hashlib
import json
from pathlib import Path
import shutil
import sys


def packages(kind):
    return {line.strip() for line in Path(f"config/packages.{kind}.txt").read_text().splitlines()
            if line.strip() and not line.lstrip().startswith("#")}


def digest(path):
    if path.is_symlink() or not path.is_file() or not path.stat().st_size:
        raise ValueError(f"Invalid package archive {path}")
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def process(action, kind):
    arch = kind == "local"
    target = Path("repo") / ("repo" if arch else "ultramarine")
    suffixes = (".pkg.tar.zst", ".pkg.tar.xz") if arch else (".rpm",)
    manifest = target / "release-packages.json"
    if action == "stage":
        source = Path("build-output") / target.name
        cache = source / ".build-cache" if arch else source.parent / ".fedora-cache"
        target.mkdir(parents=True, exist_ok=True)
        selected = {}
        for pkg in sorted(packages(kind)):
            lines = (cache / pkg).read_text().splitlines()
            if len(lines) < 2:
                raise ValueError(f"No outputs for {pkg}")
            selected[pkg] = lines[1:]
        if arch:
            mirrored = json.loads(Path("build-output/mirrors.json").read_text())
            if set(mirrored) != packages("upstream") or selected.keys() & mirrored.keys():
                raise ValueError("Upstream package selection mismatch")
            selected.update(mirrored)
        for names in selected.values():
            for name in names:
                if Path(name).name != name or not name.endswith(suffixes):
                    raise ValueError(f"Invalid output name {name}")
                src = source / name
                if src.is_symlink() or (target / name).exists():
                    raise ValueError(f"Unexpected or duplicate output {name}")
                shutil.copyfile(src, target / name)
        manifest.write_text(json.dumps({pkg: {n: digest(target / n) for n in names}
                                        for pkg, names in selected.items()}, sort_keys=True))
    entries = json.loads(manifest.read_text())
    wanted = packages(kind) | (packages("upstream") if arch else set())
    if not wanted or set(entries) != wanted or not all(entries.values()):
        raise ValueError(f"Package list mismatch for {kind}")
    expected = {name: sha for group in entries.values() for name, sha in group.items()}
    actual = {p.name: digest(p) for p in target.iterdir() if p.name.endswith(suffixes)}
    if expected != actual:
        raise ValueError(f"Unexpected, missing or changed archives in {target}")


if __name__ == "__main__":
    process(*sys.argv[1:])
