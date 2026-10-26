# cowbar -- status relay for the cow window manager.

cowbar_inc = [
    include_directories('.'),
    include_directories('../include'),
    include_directories('../vendor'),
]

executable('cowbar',
    'src/cowbar.c',
    dependencies: [support_base_dep, support_transport_dep],
    include_directories: cowbar_inc,
    install: true,
)
