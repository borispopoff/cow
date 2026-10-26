# cowiconman -- FvwmIconMan-style window list for cow.


iconman_deps = [support_graphics_dep, support_events_dep, module_protocol_dep]

cowiconman = executable('cowiconman',
    ['src/cowiconman.c'],
    include_directories: [
        include_directories('../..'),
        include_directories('../../vendor'),
        include_directories('../../include'),
    ],
    dependencies: iconman_deps,
    install: true,
)
