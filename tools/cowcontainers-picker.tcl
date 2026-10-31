namespace eval picker { variable items {}; variable mode {}; variable filter {}; variable generation 0 }
proc picker::open {mode} {
    if {$::draft::busy} { return }
    set generation [incr ::picker::generation]
    set ::picker::mode $mode
    if {[winfo exists .picker]} { destroy .picker }
    toplevel .picker
    wm title .picker "Choose an application or window"
    ttk::entry .picker.filter -textvariable picker::filter
    bind .picker.filter <KeyRelease> {picker::draw}
    listbox .picker.list -width 70 -height 18 -exportselection false
    ttk::button .picker.choose -text Choose -command picker::choose
    ttk::label .picker.hint -wraplength 500 -text "Installed applications may need an explicit application ID or a command option for a unique ID. Check it before applying."
    pack .picker.filter .picker.list .picker.choose .picker.hint -fill x -padx 8 -pady 4
    bind .picker.list <Double-Button-1> {picker::choose}
    set ::picker::items {}; set ::picker::filter {}
    if {$mode eq "windows"} { draft::fetch [list picker::deliver $generation picker::windows]
    } else { transport::request {cow-appmenu --format json} [list picker::deliver $generation picker::apps] 0 }
}
proc picker::deliver {generation callback ok data} {
    if {$generation != $::picker::generation || ![winfo exists .picker]} { return }
    {*}$callback $ok $data
}
proc picker::windows {ok data} {
    if {![winfo exists .picker]} { return }
    if {!$ok} { .picker.hint configure -text $data; return }
    foreach w [dict get $data window] {
        if {[string match cow-pane:* [dict get $w app_id]] || [string match cow-container:* [dict get $w app_id]]} { continue }
        lappend ::picker::items [dict create label "[dict get $w title] — [dict get $w app_id]" window [dict get $w id]]
    }
    draw
}
proc picker::apps {ok data} {
    if {![winfo exists .picker]} { return }
    if {!$ok} { .picker.hint configure -text $data; return }
    foreach app [dict get $data applications] {
        if {![dict get $app available]} { continue }
        set id [expr {[dict exists $app StartupWMClass] ? [dict get $app StartupWMClass] : {}}]
        lappend ::picker::items [dict create label [dict get $app Name] app $id \
            command "cow-appmenu --launch [shell_quote [dict get $app file]]"]
    }
    draw
}
proc picker::shell_quote {s} { return "'[string map [list ' '\\''] $s]'" }
proc picker::draw {} {
    .picker.list delete 0 end
    set ::picker::shown {}
    foreach item $::picker::items {
        if {$::picker::filter ne {} && [string first [string tolower $::picker::filter] [string tolower [dict get $item label]]] < 0} { continue }
        .picker.list insert end [dict get $item label]
        lappend ::picker::shown $item
    }
}
proc picker::choose {} {
    set index [.picker.list curselection]
    if {$index eq {} || ![winfo exists .draft]} { return }
    set item [lindex $::picker::shown $index]
    if {[dict exists $item window]} {
        set ::draft::window [dict get $item window]; set ::draft::command {}; set ::draft::app_id {}
    } else {
        set ::draft::window {}; set ::draft::command [dict get $item command]; set ::draft::app_id [dict get $item app]
        if {$::draft::app_id eq {}} { set ::draft::message "Choose the application's actual ID before applying this launch assignment." }
    }
    destroy .picker
}
