# cowbar -- status relay for the cow window manager.

cowbar_inc = [
    include_directories('.'),
    include_directories('..'),
    include_directories('../include'),
    include_directories('../vendor'),
]

cowbar = executable('cowbar',
    'src/cowbar.c',
    dependencies: [support_base_dep, support_transport_dep],
    include_directories: cowbar_inc,
    install: true,
)

stream_test_python = find_program('python3', required: false)
if stream_test_python.found()
    test('cowbar-stream', stream_test_python,
        args: [files('../tests/cowbar-stream.py'), cowbar])
endif
