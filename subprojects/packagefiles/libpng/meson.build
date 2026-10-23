project('libpng', 'c', version: '1.6.59')
zlib_dep = dependency('zlib')
conf = configure_file(input: 'scripts/pnglibconf.h.prebuilt', output: 'pnglibconf.h', copy: true)
png = static_library('png16', files('png.c', 'pngerror.c', 'pngget.c', 'pngmem.c', 'pngpread.c',
  'pngread.c', 'pngrio.c', 'pngrtran.c', 'pngrutil.c', 'pngset.c', 'pngtrans.c', 'pngwio.c',
  'pngwrite.c', 'pngwtran.c', 'pngwutil.c'),
  c_args: ['-DPNG_ARM_NEON_OPT=0', '-DPNG_POWERPC_VSX_OPT=0', '-DPNG_INTEL_SSE_OPT=0'],
  include_directories: include_directories('.'), dependencies: zlib_dep, install: true)
png_dep = declare_dependency(link_with: png, include_directories: include_directories('.'),
  dependencies: zlib_dep, version: meson.project_version())
meson.override_dependency('libpng', png_dep)
meson.override_dependency('libpng16', png_dep)
install_headers('png.h', 'pngconf.h', conf, subdir: 'libpng16')
pkg = import('pkgconfig')
pkg.generate(png, filebase: 'libpng16', subdirs: 'libpng16', requires_private: zlib_dep,
  name: 'libpng', description: 'PNG image library')
pkg.generate(filebase: 'libpng', name: 'libpng', description: 'PNG image library',
  version: meson.project_version(), requires: 'libpng16')
