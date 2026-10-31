namespace eval controls { variable action Show; variable target {}; variable name {} }
proc controls::container {} {
    foreach c $::viewer::containers { if {[dict get $c id] eq $::viewer::selected} { return $c } }
    error "Select a container first."
}
proc controls::base {} {
    set c [container]
    if {[dict get $c attached]} { error "This layout belongs to a module." }
    if {[dict get $c name] ne {}} { return "window-container -G [draft::quote [dict get $c name]]" }
    set id [dict get $c active_window_id]
    if {$id in {{} null}} { error "This unnamed container has no active window." }
    return "window-container -t [draft::quote #$id]"
}
proc controls::apply {} {
    if {[catch {
        set base [base]
        if {$::viewer::selected_pane eq {}} { error "Select a pane in the tree or canvas first." }
        append base " -b [draft::quote #$::viewer::selected_pane]"
        set options [dict get [dict create Show {-v on} Hide {-v off} Collapse/expand -c \
            {Zoom pane} {-z container} {Zoom column} {-z column} Unzoom {-z off} \
            {Toggle title} -T {Restore titles} -U {Equal sizes} -q] $::controls::action]
        viewer::request [list "$base $options"] viewer::focused
    } error]} { set ::viewer::message $error }
}
proc controls::rename {} {
    if {[catch {set c [container]; set base [base]} error]} { set ::viewer::message $error; return }
    if {[winfo exists .rename]} { destroy .rename }
    toplevel .rename
    wm title .rename "Rename container"
    set ::controls::name [dict get $c name]
    ttk::entry .rename.name -textvariable controls::name
    ttk::button .rename.apply -text Rename -command [list controls::renamed $base]
    pack .rename.name .rename.apply -padx 8 -pady 8
}
proc controls::renamed {base} {
    if {$::controls::name eq {}} { return }
    viewer::request [list "$base -N [draft::quote $::controls::name]"] viewer::focused
    destroy .rename
}
proc controls::move {} {
    if {$::viewer::selected_window eq {}} { set ::viewer::message "Select an application tab first."; return }
    if {[winfo exists .move]} { destroy .move }
    toplevel .move
    wm title .move "Move selected tab"
    set ::controls::source $::viewer::selected_window
    set ::controls::destinations {}
    listbox .move.list -width 60 -height 14 -exportselection false
    foreach p $::viewer::panes {
        set cname [dict get $p container_name]
        if {$cname eq {}} { continue }
        .move.list insert end "$cname / [dict get $p name] (#[dict get $p id])"
        lappend ::controls::destinations [list $cname [dict get $p id]]
    }
    ttk::button .move.apply -text "Move tab" -command controls::moved
    pack .move.list .move.apply -padx 8 -pady 8
}
proc controls::moved {} {
    set i [.move.list curselection]
    if {$i eq {}} { return }
    lassign [lindex $::controls::destinations $i] name pane
    viewer::request [list "window-container -G [draft::quote $name] -b [draft::quote #$pane] -s [draft::quote #$::controls::source] -a"] viewer::focused
    destroy .move
}
proc controls::build {} {
    ttk::frame .controls -padding 8
    ttk::combobox .controls.action -state readonly -textvariable controls::action -values \
        {Show Hide Collapse/expand {Zoom pane} {Zoom column} Unzoom {Toggle title} {Restore titles} {Equal sizes}}
    ttk::button .controls.apply -text "Apply to pane" -command controls::apply
    ttk::button .controls.rename -text "Rename container…" -command controls::rename
    ttk::button .controls.move -text "Move selected tab…" -command controls::move
    pack .controls.action .controls.apply .controls.rename .controls.move -side left -padx 4
    pack .controls -fill x
}
