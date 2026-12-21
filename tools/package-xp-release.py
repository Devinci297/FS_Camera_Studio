"""Build the standalone Windows plugin from the same payload as Setup."""
from pathlib import Path
import hashlib,json,zipfile
root=Path(__file__).resolve().parents[1]
version=(root/'VERSION').read_text().strip()
out=root/'dist'/version
xp=root/'build/installer'/version/'xplane'
info=json.loads((out/'BUILD-INFO.json').read_bytes())
assert info['buildId']==info['xplaneVersion']==version and not info['testHarness']
files={f.relative_to(xp).as_posix():f for f in xp.rglob('*') if f.is_file()}
assert {n:hashlib.sha256(f.read_bytes()).hexdigest() for n,f in files.items()}==info['xplanePluginFiles']
assert b'fscs-factory-v1.json' in files['win_x64/XPCameraStudio.xpl'].read_bytes()
archive=out/f'XP-Camera-Studio-{version}-Windows.zip'
with zipfile.ZipFile(archive,'w',compression=zipfile.ZIP_DEFLATED) as z:
    for name,f in sorted(files.items()):z.write(f,'XPCameraStudio/'+name)
    for name in ('FS-Camera-Studio-Manual.pdf','THIRD-PARTY-NOTICES.txt'):z.write(out/name,name)
    z.writestr('README.txt',f'''XP Camera Studio {version} for X-Plane 12.4.4 or later, Windows x64

Close X-Plane. Keep a backup of customized files before upgrading.
Copy XPCameraStudio into X-Plane 12/Resources/plugins.
Check Resources/plugins/XPCameraStudio/win_x64/XPCameraStudio.xpl exists.
Keep the ui folder and XPCSKeyHelper.exe with the plugin.
The Windows installer is optional. Use only one installation method.

Open Plugins > XP Camera Studio > Editor. Load an aircraft and check
Profiles. Matching views open automatically. Save edits with Ctrl+S.
Saved profiles live in Output/preferences/XPCameraStudio. Leave them
in place on upgrades. Aircraft geometry and cabin layouts may vary.

With a Studio view active, scroll over the flight view to zoom.
Adjust speed and smoothing in Settings > Movement. Zero smoothing
applies each click immediately. Hold Alt to scroll a cockpit knob.

https://github.com/Devinci297/FS_Camera_Studio/releases/tag/v{version}
''')
with zipfile.ZipFile(archive) as z:
    assert z.testzip() is None and len(z.namelist())==len(files)+3
    for name,f in files.items():assert z.read('XPCameraStudio/'+name)==f.read_bytes()
checksum=out/'SHA256SUMS.txt'
checksum.write_text(''.join(hashlib.sha256(f.read_bytes()).hexdigest()+'  '+f.name+'\n'
                            for f in sorted(out.iterdir()) if f!=checksum and f.is_file()),encoding='ascii')
print(archive,archive.stat().st_size)

