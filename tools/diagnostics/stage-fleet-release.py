"""Assemble release from unchanged compiled toolbar definitions and fresh staged pages."""
import hashlib,json,shutil,sys
from pathlib import Path
root=Path(__file__).resolve().parents[2]
v=(root/'VERSION').read_text().strip()
review=root/'build/release'/v
source=review/'project/PackageSources'
host=root/'package/validated-host'
dest=review/'fs-camera-studio'
def inventory(folder):
    return {p.relative_to(folder).as_posix():hashlib.sha256(p.read_bytes()).hexdigest()
            for p in sorted(folder.rglob('*')) if p.is_file()}
receipt=json.loads((root/'package/validated-host.json').read_bytes())
assert inventory(host)==receipt['files']
assert not dest.exists()
shutil.copytree(host/'InGamePanels',dest/'InGamePanels')
shutil.copytree(source/'html_ui',dest/'html_ui')
shutil.copytree(source/'modules',dest/'modules')
panel=dest/'html_ui/InGamePanels/FSCameraStudio'
assert (panel/'version.js').read_text().strip()==(root/'ui/version.js').read_text().strip()
assert (panel/'aircraft-footprints.js').read_bytes()==(root/'ui/aircraft-footprints.js').read_bytes()
for page in ['main','mini']:
    assert (dest/'InGamePanels'/('fscs-camera-'+('studio' if page=='main' else 'mini')+'.spb')).is_file()
    html=(panel/(page+'.html')).read_text()
    for name in ['studio.css','camera-plan.js','airliners.js','app.js','surface-'+page+'.js']:
        assert name in html and (panel/name).is_file(),name
wasm=dest/'modules/FSCameraStudio.wasm'
assert wasm.read_bytes()[:4]==b'\0asm' and b'fscs-factory-v1.json' in wasm.read_bytes()
entries=[dict(path=p.relative_to(dest).as_posix(),size=p.stat().st_size,date=p.stat().st_mtime_ns//100+116444736000000000)
         for p in sorted(dest.rglob('*')) if p.is_file()]
manifest=json.loads((host/'manifest.json').read_bytes())
manifest.update(package_version=v,total_package_size=str(sum(i['size'] for i in entries)))
(dest/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
(dest/'layout.json').write_text(json.dumps({'content':entries},indent=2)+'\n')
(review/'staged.json').write_text(json.dumps(dict(version=v,baseline=receipt['baseline'],liveVerified=False,files=inventory(dest)),indent=2)+'\n')
print('Verified package:',dest)
