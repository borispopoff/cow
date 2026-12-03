# cowbar -- status relay for the cow window manager.

cowbar_inc = [
    include_directories('.'),
    include_directories('..'),
    include_directories('../include'),
    include_directories('../vendor'),
]

workspace_protocol = wl_mod.scan_xml(
    wl_proto_dir / 'staging/ext-workspace/ext-workspace-v1.xml',
)

cowbar = executable('cowbar',
    'src/cowbar.c',
    'src/workspaces.c',
    workspace_protocol,
    dependencies: [support_base_dep, support_transport_dep, wayland_client],
    include_directories: cowbar_inc,
    install: true,
)

stream_test_python = find_program('python3', required: false)
if stream_test_python.found()
    test('cowbar-stream', stream_test_python,
        args: [files('../tests/cowbar-stream.py'), cowbar])
endif
