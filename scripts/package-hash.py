"""Hash package inputs identically in CI and the two build containers."""
import hashlib
import os
from pathlib import Path
import sys
import subprocess
import shutil


def inputs(root):
    if root.is_file():
        yield root
        return
    if not root.is_dir():
        raise FileNotFoundError(root)
    # A mounted source-only tree may have no Git metadata. On a checkout,
    # exclude ignored build products while still seeing new local sources.
    repo = next((p for p in root.resolve().parents if (p / '.git').exists()), None)
    if repo and shutil.which('git'):
        # The build container runs as root on a host-owned checkout.
        git = ['git']
        if repo == Path('/work'):
            git += ['-c', 'safe.directory=/work']
        files = subprocess.check_output(
            git + ['-C', str(root), 'ls-files', '-z', '--cached', '--others',
             '--exclude-standard', '--', '.'])
        for name in sorted(set(files.split(b'\0')) - {b''}):
            path = root / os.fsdecode(name)
            if '.pkg.tar.' in path.name or '.src.tar.' in path.name or path.name.endswith('.rpm'):
                continue
            if path.is_file() or path.is_symlink():
                yield path
        return
    for directory, dirs, files in os.walk(root, onerror=fail):
        # makepkg runs in a private copy. src/ is real source in several packages.
        dirs[:] = sorted(d for d in dirs if d not in {'.git', '__pycache__'})
        for name in dirs[:]:
            if (Path(directory) / name).is_symlink():
                dirs.remove(name)
                yield Path(directory) / name
        for name in sorted(files):
            if '.pkg.tar.' not in name and '.src.tar.' not in name and not name.endswith('.rpm'):
                yield Path(directory) / name


def fail(error):
    raise error


def digest(roots):
    result = hashlib.sha256(b'lapis-package-inputs-v2')
    for root in roots:
        result.update(b'\0root\0' + os.fsencode(root.name))
        for path in sorted(inputs(root)):
            result.update(b'\0' + os.fsencode(path.relative_to(root)) + b'\0')
            result.update(bytes([bool(path.lstat().st_mode & 0o111)]))
            if path.is_symlink():
                result.update(os.fsencode(os.readlink(path)))
                continue
            with path.open('rb') as stream:
                result.update(hashlib.file_digest(stream, 'sha256').digest())
    return result.hexdigest()


if __name__ == '__main__':
    if sys.argv[1] == '--stage':
        root, dest = map(Path, sys.argv[2:])
        for path in sorted(inputs(root)):
            target = dest / path.relative_to(root)
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(path, target, follow_symlinks=False)
    else:
        print(digest(map(Path, sys.argv[1:])))
