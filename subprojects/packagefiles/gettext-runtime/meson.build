project('gettext-runtime', 'c', version: '1.0', meson_version: '>=1.4')
if meson.is_cross_build()
  error('The gettext-runtime fallback currently supports native builds only')
endif
python = import('python').find_installation('python3')
cc = meson.get_compiler('c')

tools = meson.global_source_root() / 'subprojects/packagefiles/native-tools'
native_prefix = meson.current_build_dir() / 'stage' / get_option('prefix').strip('/')
flags = []
foreach flag : get_option('c_args')
  flags += '--cflag=' + flag
endforeach
foreach flag : get_option('c_link_args')
  flags += '--ldflag=' + flag
endforeach
native_lib = custom_target('gettext-runtime-archive', output: ['libintl.a', 'native-ready.h'],
  command: [python, tools / 'build-autotools.py',
    '--source', meson.current_source_dir() / 'gettext-runtime', '--build', meson.current_build_dir() / 'autotools',
    '--depfile', '@DEPFILE@',
    '--prefix', get_option('prefix'), '--libdir', get_option('libdir'),
    '--cc', ' '.join(cc.cmd_array()),
    '--pkg-config-path', ':'.join([meson.global_build_root() / 'meson-uninstalled'] + get_option('pkg_config_path')),
    '--library', 'libintl.a',  flags,
    '--', '--disable-shared', '--enable-static', '--with-pic', '--disable-java', '--disable-csharp', '--disable-libasprintf', '--disable-acl'],
  build_by_default: true, depfile: 'native.d',
  install: true, install_dir: [get_option('libdir'), false],
  depend_files: [tools / 'build-autotools.py', files('gettext-runtime/configure')])
gettext_runtime_dep = declare_dependency(sources: native_lib[1], link_with: native_lib[0],
  compile_args: ['-I' + (native_prefix / get_option('includedir'))],
  version: meson.project_version())
meson.override_dependency('intl', gettext_runtime_dep)
import('pkgconfig').generate(name: 'intl', filebase: 'intl', version: meson.project_version(),
  description: 'gettext-runtime native library', libraries: [native_lib[0]],
  extra_cflags: ['-I${native_includedir}'],
  variables: {'native_libdir': '${libdir}', 'native_includedir': '${includedir}'},
  uninstalled_variables: {'native_libdir': native_prefix / get_option('libdir'),
    'native_includedir': native_prefix / get_option('includedir')})
meson.add_install_script(python, tools / 'install-autotools.py', native_prefix)
