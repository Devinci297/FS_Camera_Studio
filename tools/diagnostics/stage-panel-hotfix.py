"""Stage a reviewed MSFS toolbar update with its previously verified WASM binary."""
import argparse
import hashlib
import json
import shutil
from pathlib import Path

root = Path(__file__).resolve().parents[2]
version = (root / 'VERSION').read_text().strip()
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--wasm', required=True, type=Path)
args = parser.parse_args()


def inventory(folder):
    return {p.relative_to(folder).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in sorted(folder.rglob('*')) if p.is_file()}


host = root / 'package/validated-host'
host_receipt = json.loads((root / 'package/validated-host.json').read_bytes())
pin = json.loads((root / f'package/releases/{version}.json').read_bytes())
if inventory(host) != host_receipt['files']:
    raise ValueError('Reviewed MSFS panel files differ from their receipt.')
module = 'modules/FSCameraStudio.wasm'
expected = dict(host_receipt['files'], **{module: pin['wasmSha256']})
if hashlib.sha256(args.wasm.read_bytes()).hexdigest() != expected[module]:
    raise ValueError('This hotfix requires the original release WASM binary.')

review = root / 'build/release' / version
out = review / 'fs-camera-studio'
if not out.exists():
    shutil.copytree(host, out)
    (out / 'modules').mkdir()
    shutil.copy2(args.wasm, out / module)
if inventory(out) != expected:
    raise ValueError(f'Staged package differs from reviewed files at {out}')
(review / 'staged.json').write_text(json.dumps(dict(version=version, files=expected,
    baseline=host_receipt['baseline'], liveVerified=False), indent=2) + '\n', encoding='utf-8')
print(f'Staged {len(expected)} verified files at {out}')
