project('ncurses', 'c', version: '6.6', meson_version: '>=1.4')
if meson.is_cross_build()
  error('The ncurses fallback currently supports native builds only')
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
native_lib = custom_target('ncurses-archive', output: ['libncursesw.a', 'native-ready.h'],
  command: [python, tools / 'build-autotools.py',
    '--source', meson.current_source_dir(), '--build', meson.current_build_dir() / 'autotools',
    '--depfile', '@DEPFILE@',
    '--prefix', get_option('prefix'), '--libdir', get_option('libdir'),
    '--cc', ' '.join(cc.cmd_array()),
    '--pkg-config-path', ':'.join([meson.global_build_root() / 'meson-uninstalled'] + get_option('pkg_config_path')),
    '--library', 'libncursesw.a',  flags,
    '--', '--enable-widec', '--without-shared', '--without-debug', '--without-cxx', '--without-cxx-binding', '--without-progs', '--without-tests', '--without-ada', '--enable-pc-files', '--with-terminfo-dirs=/usr/share/terminfo:/usr/local/share/terminfo:/opt/local/share/terminfo'],
  build_by_default: true, depfile: 'native.d',
  install: true, install_dir: [get_option('libdir'), false],
  depend_files: [tools / 'build-autotools.py', files('configure')])
ncurses_dep = declare_dependency(sources: native_lib[1], link_with: native_lib[0],
  compile_args: ['-I' + (native_prefix / get_option('includedir')), '-I' + (native_prefix / get_option('includedir') / 'ncursesw')],
  version: meson.project_version())
meson.override_dependency('ncursesw', ncurses_dep)
import('pkgconfig').generate(name: 'ncursesw', filebase: 'ncursesw', version: meson.project_version(),
  description: 'ncurses native library', libraries: [native_lib[0]],
  extra_cflags: ['-I${native_includedir}', '-I${native_includedir}/..'],
  variables: {'native_libdir': '${libdir}', 'native_includedir': '${includedir}/ncursesw'},
  uninstalled_variables: {'native_libdir': native_prefix / get_option('libdir'),
    'native_includedir': native_prefix / get_option('includedir') / 'ncursesw'})
meson.add_install_script(python, tools / 'install-autotools.py', native_prefix)
