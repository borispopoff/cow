# cowident -- FvwmIdent-style window identifier for cow.
#
# Two phases: a fullscreen wlr-layer-shell overlay captures the next click,
# and an xdg-toplevel popup displays the resulting window's properties using
# cow's configured titlebar font.

ident_generated = wl_mod.scan_xml(
    wl_proto_dir / 'unstable/xdg-output/xdg-output-unstable-v1.xml',
    '../../protocol/wlr-layer-shell-unstable-v1.xml',
)

ident_deps = [
    support_graphics_dep, support_transport_dep, module_protocol_dep,
    dependency('wayland-client'),
    dependency('wayland-cursor'),
    dependency('cairo'),
    dependency('pangocairo'),
    dependency('fontconfig'),
    dependency('xkbcommon'),
]

executable('cowident',
    ['src/cowident.c'] + ident_generated,
    include_directories: [
        include_directories('../..'),
        include_directories('../../include'),
        include_directories('../../vendor'),
    ],
    dependencies: ident_deps,
    install: true,
)
