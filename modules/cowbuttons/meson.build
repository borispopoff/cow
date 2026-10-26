# cowbuttons -- FvwmButtons-style button panel for cow.


buttons_deps = [support_graphics_dep, support_events_dep, module_protocol_dep]

buttons_include_dirs = [
        include_directories('../..'),
        include_directories('../../vendor'),
        include_directories('../../include'),
]
cowbuttons = executable('cowbuttons',
    ['src/cowbuttons.c'],
    include_directories: buttons_include_dirs,
    dependencies: buttons_deps,
    install: true,
)
buttons_applications_test = executable('test-buttons-applications',
    ['../../tests/buttons-applications.c'],
    include_directories: buttons_include_dirs,
    dependencies: buttons_deps,
)
