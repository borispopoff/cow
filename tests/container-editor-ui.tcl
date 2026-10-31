# Run with xvfb-run -a wish tests/container-editor-ui.tcl; never touches CoW.
set root [file dirname [file dirname [file normalize [info script]]]]
source [file join $root tools cowcontainers.tcl]
proc check {condition} { if {![uplevel 1 [list expr $condition]]} { error "check failed: $condition" } }
proc bgerror {message} { puts stderr $::errorInfo; exit 1 }
if {[catch {
    draft::open
    update
    set ::draft::pane_name alpha
    check {[draft::save_pane]}
    draft::split down
    draft::split right
    set ::draft::share 35
    draft::resize
    update
    check {[dict size $::draft::panes] == 3}
    check {[dict get $::draft::tree second share] == 3500}
    set ::draft::swap_target 1
    draft::swap
    draft::undo
    draft::redo
    set commands [draft::commands]
    check {[llength $commands] == 2}
    set ::draft::app_id sample
    set ::draft::command {printf '%s' "$HOME"}
    check {[draft::save_pane]}
    check {[llength [draft::commands]] == 4}
    set f [file tempfile path]
    close $f
    draft::write_file $path [dict create version 1 state [draft::state] existing {} edit_id {} original_name {} token {}]
    set f [open $path]; set data [read $f]; close $f; file delete $path
    check {[dict get [draft::decode $data] state tree] eq $::draft::tree}
    draft::copy_layout
    update
    check {[dict get $::draft::tree second share] == 3500}
    # Exercise the actual Save/Open actions without interactive file dialogs.
    set f [file tempfile ::draft_test_path]; close $f
    rename tk_getSaveFile real_getSaveFile
    rename tk_getOpenFile real_getOpenFile
    rename tk_messageBox real_messageBox
    proc tk_getSaveFile {args} { return $::draft_test_path }
    proc tk_getOpenFile {args} { return $::draft_test_path }
    proc tk_messageBox {args} { return yes }
    draft::save
    set saved [draft::state]
    draft::split up
    draft::load
    check {[draft::state] eq $saved}
    file delete $::draft_test_path
    # Picker commands use the catalogue launcher, not desktop Exec parsing.
    rename transport::request transport::real_request
    proc transport::request {argv callback args} {
        {*}$callback 1 [dict create applications [list [dict create Name Sample available true StartupWMClass sample file {/tmp/a file.desktop}]]]
    }
    picker::open apps
    .picker.list selection set 0
    picker::choose
    check {$::draft::app_id eq "sample"}
    check {$::draft::command eq "cow-appmenu --launch '/tmp/a file.desktop'"}
    # Failed application requests unlock the UI and require a live reload.
    draft::lock 1
    draft::next 0 "test failure"
    check {!$::draft::busy && $::draft::uncertain}
    draft::create
    check {[string match {*Reload*} $::draft::message]}
    puts "Container editor UI checks passed"
} message options]} {
    puts stderr [dict get $options -errorinfo]
    destroy .
    exit 1
}
destroy .
exit 0
