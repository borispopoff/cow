# Graphical modules use identical scanner options and protocol versions.
module_generated = wl_mod.scan_xml(
    wl_proto_dir / 'stable/xdg-shell/xdg-shell.xml',
    wl_proto_dir / 'staging/cursor-shape/cursor-shape-v1.xml',
    wl_proto_dir / 'unstable/tablet/tablet-unstable-v2.xml',
)
module_generated_headers = []
foreach source : module_generated
    if source.full_path().endswith('.h')
        module_generated_headers += source
    endif
endforeach
module_protocols = static_library('cow-module-protocols',
    module_generated + files('../src/module_cursor.c'),
    include_directories: [include_directories('.'), include_dirs],
    dependencies: wayland_client,
)
module_protocol_dep = declare_dependency(
    link_with: module_protocols,
    sources: module_generated_headers,
    include_directories: include_directories('.'),
    dependencies: wayland_client,
)

subdir('cowclock')
subdir('cowdiag')
subdir('cowbuttons')
subdir('cowident')
subdir('cowiconman')
subdir('cowpager')
subdir('cowrearrange')
