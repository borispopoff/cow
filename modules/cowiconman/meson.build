# cowiconman -- FvwmIconMan-style window list for cow.


iconman_deps = [support_graphics_dep, support_events_dep, module_protocol_dep]

cowiconman = executable('cowiconman',
    ['src/cowiconman.c', 'src/iconman-model.c'],
    include_directories: [
        include_directories('../..'),
        include_directories('../../vendor'),
        include_directories('../../include'),
    ],
    dependencies: iconman_deps,
    install: true,
)

iconman_model_test = executable('test-iconman-model',
    ['../../tests/iconman-model.c', 'src/iconman-model.c'],
    include_directories: [include_directories('../../include'),
        include_directories('../../vendor')],
)
test('iconman-model', iconman_model_test)
