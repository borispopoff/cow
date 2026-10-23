#!/usr/bin/env python3
"""Build an Autotools library as a Meson target, after native prerequisites."""
import argparse
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess

parser = argparse.ArgumentParser()
for name in ('source', 'build', 'prefix', 'libdir', 'pkg-config-path', 'cc', 'depfile'):
    parser.add_argument('--' + name, required=True)
parser.add_argument('--library', action='append', required=True)
parser.add_argument('--package', action='append', default=[])
parser.add_argument('--cflag', action='append', default=[])
parser.add_argument('--ldflag', action='append', default=[])
parser.add_argument('options', nargs=argparse.REMAINDER)
args = parser.parse_args()
build = Path(args.build)
build.mkdir(parents=True, exist_ok=True)
stage = build.parent / 'stage'
prefix = Path(args.prefix)
if not prefix.is_absolute() or Path(args.libdir).is_absolute():
    raise SystemExit('Native fallback requires an absolute prefix and relative libdir')
installed = stage / prefix.relative_to(prefix.anchor)
env = dict(os.environ)
# Upstream generators process byte-oriented locale tables.
env['LC_ALL'] = 'C'
env['CC'] = args.cc
env['PKG_CONFIG_PATH'] = os.pathsep.join(filter(None, [args.pkg_config_path, env.get('PKG_CONFIG_PATH', '')]))
env['CFLAGS'] = shlex.join(['-O2', '-fPIC', *args.cflag])
env['LDFLAGS'] = shlex.join(args.ldflag)
if args.package:
    for variable, flag in [('CPPFLAGS', '--cflags'), ('LIBS', '--libs')]:
        env[variable] = subprocess.check_output(
            ['pkg-config', flag, '--static', *args.package], env=env, text=True).strip()
options = args.options[1:] if args.options[:1] == ['--'] else args.options
command = [str(Path(args.source) / 'configure'), '--prefix=' + args.prefix,
           '--libdir=' + str(prefix / args.libdir), *options]
settings = {'command': command, 'env': {key: env.get(key, '') for key in
            ['CC', 'CFLAGS', 'CPPFLAGS', 'LDFLAGS', 'LIBS', 'PKG_CONFIG_PATH']}}
stamp = build / '.meson-native-config.json'
serialized = json.dumps(settings, sort_keys=True)
if not (build / 'config.status').exists() or not stamp.exists() or stamp.read_text() != serialized:
    subprocess.run(command, cwd=build, env=env, check=True)
    stamp.write_text(serialized)
subprocess.run(['make', '-j2'], cwd=build, env=env, check=True)
subprocess.run(['make', 'install', 'DESTDIR=' + str(stage)], cwd=build, env=env, check=True)
for name in args.library:
    archive = installed / args.libdir / name
    output = build.parent / name
    if not output.exists() or archive.read_bytes() != output.read_bytes():
        shutil.copy2(archive, output)

ready = build.parent / "native-ready.h"
if not ready.exists():
    ready.write_text("/* Native dependency headers are available. */\n")

# Let Ninja skip unchanged dependency builds. The archive uses an out-of-tree
# build, so these are source inputs rather than generated build products.
def escape(path):
    return str(path).replace('\\', '\\\\').replace(' ', '\\ ').replace('#', '\\#').replace('$', '$$')

inputs = [path for path in Path(args.source).rglob('*') if path.is_file()]
inputs.append(Path(__file__))
Path(args.depfile).write_text(escape(build.parent / args.library[0]) + ': ' +
                             ' '.join(escape(path) for path in inputs) + '\n')
