"""Build a shareable, offline Windows setup from an explicitly verified package.

One setup for both simulators: the verified MSFS 2024 package and the X-Plane 12 plugin folder built by CMake
(XP Camera Studio, -DFSCS_BUILD_XPLANE=ON). The user picks MSFS, X-Plane or both. No SDK compile or simulator
writes occur. Inno Setup 6.7.3 is a build-only tool.
"""
import argparse
import hashlib
import json
import re
import shutil
import subprocess
import zipfile
from datetime import datetime, timezone
from pathlib import Path, PurePosixPath

ROOT = Path(__file__).resolve().parents[1]


# The installer-test harness: test process names for the guards, and its own app ID, name and folder, so it can run
# beside a real installation without touching its registration, backups or start-menu entries.
HARNESS_DEFINES = ('#define UpdateProtocol "fscamerastudio-test"\n'
                   '#define SimulatorProcessName "FSCS-Installer-Test-Sim.exe"\n'
                   '#define XPlaneProcessName "FSCS-Installer-Test-XPlane.exe"\n'
                   '#define SetupAppId "{{5E0B1C3A-7A51-4C8E-9E51-2F0C7B9A11D4}"\n'
                   '#define SetupName "FS Camera Studio (Installer test)"\n'
                   '#define ControlFolder "FS Camera Studio Installer Test"\n')


def inventory(folder):
    return {p.relative_to(folder).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in sorted(folder.rglob('*')) if p.is_file()}


def xplane_plugin(args, xplane_version, pin):
    """The X-Plane plugin folder: win_x64/XPCameraStudio.xpl and the shared ui/, at the release version."""
    plugin = (ROOT / args.xplane).resolve()
    files = inventory(plugin) if plugin.is_dir() else {}
    if 'win_x64/XPCameraStudio.xpl' not in files:
        raise ValueError('X-Plane plugin not found at ' + str(plugin) + '. Build xpcs_plugin (Release) first, or pass --xplane.')
    for name in files:
        if '..' in Path(name).parts or any(c in name for c in '"\r\n;\''):
            raise ValueError('Unsafe plugin filename: ' + name)
        if not name.startswith(('win_x64/', 'ui/')) or name.startswith('ui/tests/'):
            raise ValueError('Unexpected X-Plane plugin file: ' + name)
    if f"'{xplane_version}'" not in (plugin / 'ui/version.js').read_text(encoding='utf-8-sig'):
        raise ValueError('Unexpected X-Plane plugin version: expected ' + xplane_version)
    if pin and files != pin['xplaneFiles']:
        raise ValueError('X-Plane payload differs from the pinned build for this MSFS hotfix.')
    return plugin, files


def build(args):
    if not re.fullmatch(r'\d+\.\d+\.\d+(?:-test\.\d{8}\.\d+)?', args.version):
        raise ValueError('Use a release ID such as 0.2.0 or 0.2.0-test.20261011.1')
    subprocess.run([shutil.which('pwsh') or 'powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
                    str(ROOT / 'tools/build-updater.ps1')], check=True)
    updater = ROOT / 'build/updater/FSCSUpdater.exe'
    updater_sha = hashlib.sha256(updater.read_bytes()).hexdigest()
    package = (ROOT / args.package).resolve()
    receipt = json.loads((ROOT / args.receipt).read_text(encoding='utf-8-sig'))
    actual = inventory(package)
    if actual != receipt['files']:
        raise ValueError('Package differs from the verified receipt. Build and validate a new receipt first.')
    layout = json.loads((package / 'layout.json').read_text(encoding='utf-8-sig'))
    expected = set(actual) - {'layout.json', 'manifest.json'}
    if {entry['path'] for entry in layout['content']} != expected:
        raise ValueError('Layout does not list exactly the package payload.')
    for entry in layout['content']:
        path = package / entry['path']
        if not path.resolve().is_relative_to(package) or path.stat().st_size != entry['size']:
            raise ValueError('Invalid layout entry: ' + entry['path'])
    for name in actual:
        if '..' in Path(name).parts or any(c in name for c in '"\r\n;'):
            raise ValueError('Unsafe package filename: ' + name)
        if name not in {'layout.json', 'manifest.json'} and not name.startswith(('html_ui/', 'InGamePanels/', 'modules/')):
            raise ValueError('Unexpected distributable file: ' + name)
    pin_path = ROOT / 'package/releases' / (args.version + '.json')
    pin = json.loads(pin_path.read_bytes()) if pin_path.is_file() else None
    xplane_version = pin['xplaneVersion'] if pin else args.version
    plugin, plugin_files = xplane_plugin(args, xplane_version, pin)
    if pin and actual.get('modules/FSCameraStudio.wasm') != pin['wasmSha256']:
        raise ValueError('Unexpected camera module for this panel-only release.')
    manifest = json.loads((package / 'manifest.json').read_text(encoding='utf-8-sig'))
    if manifest['package_version'] != args.version.split('-')[0]:
        raise ValueError('Installer and package versions must match.')
    panel_version = (package / 'html_ui/InGamePanels/FSCameraStudio/version.js').read_text(encoding='utf-8-sig')
    if f"'{args.version}'" not in panel_version:
        raise ValueError('Installer and app-bar versions must match.')
    stage = ROOT / ('build/installer-harness-stage' if args.test_harness else 'build/installer') / args.version
    output = ROOT / ('build/installer-harness' if args.test_harness else 'dist') / args.version
    stage.mkdir(parents=True, exist_ok=True)
    output.mkdir(parents=True, exist_ok=True)
    shutil.copy2(updater, stage / 'FSCSUpdater.exe')
    payload = stage / 'payload'
    if payload.exists() and set(inventory(payload)) != set(actual):
        raise ValueError('Unexpected stale payload files. Use a new build ID.')
    shutil.copytree(package, payload, dirs_exist_ok=True)
    assert inventory(payload) == actual
    xpayload = stage / 'xplane'
    if xpayload.exists():
        shutil.rmtree(xpayload)
    shutil.copytree(plugin, xpayload)
    assert inventory(xpayload) == plugin_files
    shutil.copy2(ROOT / 'installer/CameraStudio.iss', stage / 'CameraStudio.iss')
    shutil.copy2(ROOT / 'installer/TESTER-GUIDE.txt', stage / 'TESTER-GUIDE.txt')
    shutil.copy2(ROOT / 'output/pdf/FS-Camera-Studio-Manual.pdf', stage / 'FS-Camera-Studio-Manual.pdf')
    (stage / 'AFTER-INSTALL.txt').write_text(
        'Installation complete.\n\nMSFS 2024: open Camera Studio from the toolbar.\n'
        'X-Plane 12: Plugins > XP Camera Studio > Editor. Use Assign key binding for cameras.\n'
        'Choose your controls profile, review conflicts and choose Assign after exit.\n'
        'Native camera keys take effect on the next X-Plane launch. Other keys/buttons: X-Plane Settings.\n'
        'Airport creation: Camera library + > Create airport cameras.\n'
        'WASD follows your view; Q/E changes height; Shift boosts movement.\n'
        'Ctrl+S saves. Bindings are customizable.\n\n'
        'The tester guide is in Start > FS Camera Studio.\n'
        'Uninstall through Windows Settings > Apps. Saved profiles are preserved.\n'
        'Build: ' + args.version + '\n', encoding='utf-8')
    notices = 'FS Camera Studio - third-party notices\n\n'
    notices += 'This package includes nlohmann/json:\n\n'
    notices += (ROOT / 'third_party/nlohmann/LICENSE.MIT').read_text(encoding='utf-8')
    notices += '\n\nThe X-Plane 12 plugin is built with the X-Plane SDK:\n\n'
    notices += (ROOT / 'third_party/XPSDK/license.txt').read_text(encoding='utf-8', errors='replace')
    (stage / 'THIRD-PARTY-NOTICES.txt').write_text(notices, encoding='utf-8')
    info = dict(product='FS Camera Studio', buildId=args.version, channel='tester' if '-test.' in args.version else 'release',
                packageVersion=manifest['package_version'], minimumSimulatorVersion=manifest['minimum_game_version'],
                builtUtc=datetime.now(timezone.utc).isoformat(),
                sourceReceipt=Path(args.receipt).name, sourceTrial=Path(args.receipt).parent.name,
                packageFiles=actual, packageFileCount=len(actual),
                simulators=['MSFS 2024', 'X-Plane 12'], xplanePluginFiles=plugin_files,
                xplanePluginFileCount=len(plugin_files), xplaneVersion=xplane_version,
                preserveXPlaneOnCombinedUpgrade=bool(pin),
                liveSimulatorVerified=bool(receipt.get('liveVerified', False)),
                installerSigned=False, testHarness=args.test_harness, updaterSha256=updater_sha, updaterProtocol='fscamerastudio-test' if args.test_harness else 'fscamerastudio')
    (stage / 'BUILD-INFO.json').write_text(json.dumps(info, indent=2)+'\n', encoding='utf-8')
    numeric = args.version.split('-')[0] + '.' + (args.version.rsplit('.', 1)[1] if '-test.' in args.version else '0')
    (stage / 'release.iss').write_text(
        f'#define ReleaseVersion "{args.version}"\n#define NumericVersion "{numeric}"\n'
        f'#define ReleaseOutput "{output}"\n#define StageRoot "{stage}"\n' +
        ('#define PreserveExistingXPlane\n' if pin else '') +
        (HARNESS_DEFINES if args.test_harness else ''), encoding='utf-8-sig')
    entries, verifies, xverifies = [], [], []
    for name, sha in actual.items():
        relative = name.replace('/', '\\')
        directory = str(PurePosixPath(name).parent).replace('/', '\\')
        dest = '{app}' if directory == '.' else '{app}\\' + directory
        entries.append(f'Source: "{{#StageRoot}}\\payload\\{relative}"; DestDir: "{dest}"; Components: msfs; Flags: ignoreversion')
        verifies.append(f"    if GetSHA256OfFile(ExpandConstant('{{app}}\\{relative}')) <> '{sha}' then RaiseException('Installed file verification failed: {relative}');")
    for name, sha in plugin_files.items():
        relative = name.replace('/', '\\')
        directory = str(PurePosixPath(name).parent).replace('/', '\\')
        dest = '{code:XPlaneDir}' if directory == '.' else '{code:XPlaneDir}\\' + directory
        entries.append(f'Source: "{{#StageRoot}}\\xplane\\{relative}"; DestDir: "{dest}"; Components: xplane; Check: WriteXPlanePayload; Flags: ignoreversion')
        xverifies.append(f"    if GetSHA256OfFile(XPlaneDir('')+'\\{relative}') <> '{sha}' then RaiseException('Installed plugin verification failed: {relative}');")
    (stage / 'payload.iss').write_text('\n'.join(entries)+'\n', encoding='utf-8-sig')
    (stage / 'verify.iss').write_text(
        'procedure VerifyPayload;\nbegin\n  if MsfsSelected then begin\n' + '\n'.join(verifies) +
        '\n  end;\n  if WriteXPlanePayload then begin\n' + '\n'.join(xverifies) + '\n  end;\n' +
        f"  if GetSHA256OfFile(ExpandConstant('{{localappdata}}\\{{#ControlFolder}}\\Updater\\{{#ReleaseVersion}}\\FSCSUpdater.exe')) <> '{updater_sha}' then RaiseException('Updater verification failed.');\n" +
        'end;\n', encoding='utf-8-sig')
    compiler = (ROOT / args.compiler).resolve()
    if not compiler.is_file():
        raise ValueError('Inno Setup compiler not found. Run tools/get-installer-compiler.ps1 or pass --compiler.')
    subprocess.run([str(compiler), '/Qp', str(stage / 'CameraStudio.iss')], check=True)
    exe = output / f'FS-Camera-Studio-{args.version}-Setup.exe'
    for name in ['TESTER-GUIDE.txt', 'THIRD-PARTY-NOTICES.txt', 'BUILD-INFO.json', 'FS-Camera-Studio-Manual.pdf']:
        shutil.copy2(stage / name, output / name)
    shutil.copy2(ROOT / 'profiles/cessna-152-test.json', output / 'cessna-152-test.json')
    files = [exe.name, 'TESTER-GUIDE.txt', 'THIRD-PARTY-NOTICES.txt', 'BUILD-INFO.json', 'FS-Camera-Studio-Manual.pdf', 'cessna-152-test.json']
    checksums = ''.join(hashlib.sha256((output / name).read_bytes()).hexdigest()+'  '+name+'\n' for name in files)
    (output / 'SHA256SUMS.txt').write_text(checksums, encoding='ascii')
    archive = output / f'FS-Camera-Studio-{args.version}-Testers.zip'
    with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as bundle:
        for name in files + ['SHA256SUMS.txt']:
            bundle.write(output / name, name)
    with zipfile.ZipFile(archive) as bundle:
        assert bundle.testzip() is None
    (output / (archive.name + '.sha256')).write_text(hashlib.sha256(archive.read_bytes()).hexdigest()+'  '+archive.name+'\n', encoding='ascii')
    print(f'Built {exe}\nShare {archive}\nPackage: {len(actual)} files, byte-identical to the verified receipt.\n'
          f'X-Plane plugin: {len(plugin_files)} files from {plugin}.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--version', default=(ROOT / 'VERSION').read_text().strip())
    parser.add_argument('--package')
    parser.add_argument('--receipt')
    parser.add_argument('--xplane', default='build-xp/XPCameraStudio', help='The built X-Plane plugin folder (win_x64 and ui).')
    parser.add_argument('--compiler', default='build/installer-tools/inno/ISCC.exe')
    parser.add_argument('--test-harness', action='store_true', help='Internal lifecycle test build, always under build/, never dist/. Uses a named test process guard.')
    args = parser.parse_args()
    args.package = args.package or f'build/release/{args.version}/fs-camera-studio'
    args.receipt = args.receipt or f'build/release/{args.version}/staged.json'
    build(args)
