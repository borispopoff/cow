cowdiag_ncurses = dependency('ncursesw', allow_fallback: macos_fallbacks,
    required: get_option('cowdiag'))

if cowdiag_ncurses.found()
    executable('cowdiag',
        'src/cowdiag.c',
        'src/proc.c',
        '../../src/module_protocol.c',
        include_directories: [
            include_directories('../..'),
            include_directories('.'),
            include_directories('../../include'),
            include_directories('../../vendor'),
        ],
        dependencies: [cowdiag_ncurses, wayland_client,
            support_events_dep],
        install: true,
    )
else
    message('ncursesw not found: cowdiag will not be built')
endif
