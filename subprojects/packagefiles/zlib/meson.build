project('zlib', 'c', version: '1.3.2', meson_version: '>=1.4')
cc = meson.get_compiler('c')
z_args = []
if cc.has_header('unistd.h')
  z_args += '-DHAVE_UNISTD_H=1'
endif
zlib_lib = static_library('z', 'adler32.c', 'compress.c', 'crc32.c', 'deflate.c',
  'gzclose.c', 'gzlib.c', 'gzread.c', 'gzwrite.c', 'infback.c', 'inffast.c',
  'inflate.c', 'inftrees.c', 'trees.c', 'uncompr.c', 'zutil.c',
  c_args: z_args, include_directories: include_directories('.'), install: true)
zlib_dep = declare_dependency(link_with: zlib_lib, include_directories: include_directories('.'),
  compile_args: z_args, version: meson.project_version())
meson.override_dependency('zlib', zlib_dep)
install_headers('zlib.h', 'zconf.h')
import('pkgconfig').generate(zlib_lib, filebase: 'zlib', description: 'Deflate compression library', subdirs: '.')
