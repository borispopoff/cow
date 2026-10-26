# cowclock -- xarclock-inspired analogue clock for cow.


clock_deps = [support_graphics_dep, support_events_dep, module_protocol_dep]

executable('cowclock',
    ['src/cowclock.c'],
    include_directories: [
        include_directories('../..'),
        include_directories('../../include'),
        include_directories('../../vendor'),
    ],
    dependencies: clock_deps,
    install: true,
)
