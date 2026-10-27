# cowpager -- FvwmPager-style pager for the cow window manager.

# cowpager uses xdg-shell for a regular toplevel window so cow applies SSDs.

pager_deps = [support_graphics_dep, support_events_dep, module_protocol_dep]

pager_include_dirs = [
        include_directories('../..'),
        include_directories('../../vendor'),
        include_directories('../../include'),
]

cowpager = executable('cowpager',
    ['src/cowpager.c', 'src/pager-geometry.c'],
    include_directories: pager_include_dirs,
    dependencies: pager_deps,
    install: true,
)

pager_test = executable('test-cowpager',
    ['../../tests/cowpager.c', 'src/pager-geometry.c'],
    include_directories: pager_include_dirs,
    dependencies: pager_deps,
)
test('cowpager', pager_test)
