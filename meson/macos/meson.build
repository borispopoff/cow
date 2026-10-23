# These options apply only when a system library is missing.
wayland_options = {'default_options': ['scanner=false']}
protocol_options = {'default_options': ['tests=false']}
xkb_options = {'default_options': [
    'default_library=static',
    'enable-x11=false',
    'enable-wayland=false',
    'enable-tools=false',
    'enable-docs=false',
    'enable-xkbregistry=false',
    'enable-bash-completion=false',
]}

if not scanner_dep.found()
    subproject('wayland-scanner-native', default_options: [
        'libraries=false',
        'scanner=true',
        'tests=false',
        'documentation=false',
    ])
endif
