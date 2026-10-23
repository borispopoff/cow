# Homebrew keeps newer generators off PATH; use them if Apple's are too old.
foreach tool : [['bison', '>=3.0'], ['flex', '>=2.5.39']]
    program = find_program(tool[0], version: tool[1], native: true,
        required: false)
    if not program.found()
        program = find_program(
            '/opt/homebrew/opt' / tool[0] / 'bin' / tool[0],
            '/usr/local/opt' / tool[0] / 'bin' / tool[0],
            '/opt/local/bin' / tool[0],
            version: tool[1],
            native: true,
        )
        meson.override_find_program(tool[0], program)
    endif
endforeach
