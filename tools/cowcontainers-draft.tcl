# Local layout designer for cowcontainers.tcl. Writes require Create or Apply.
namespace eval draft {
    variable panes {}
    variable columns {}
    variable splits {}
    variable history {}
    variable selected 1
    variable nextid 1
    variable name work
    variable pane_name pane-1
    variable app_id ""
    variable command ""
    variable message "Select a pane, then add a column or row. All changes are local."
    variable busy 0
    variable queue {}
    variable launches {}
    variable ready_attempts 0
    variable edit_id ""
    variable existing {}
    variable baseline {}
    variable uncertain 0
}

proc draft::valid_name {name} {
    return [regexp {^[A-Za-z][A-Za-z0-9_.-]*$} $name]
}

proc draft::save_pane {} {
    variable panes
    variable selected
    variable pane_name
    variable app_id
    variable command
    variable message
    set unchanged [expr {[dict exists $::draft::existing $selected] &&
        $pane_name eq [dict get $::draft::existing $selected label]}]
    if {!$unchanged && ![valid_name $pane_name]} {
        set message "Pane names must start with a letter and use letters, digits, _, . or -."
        return 0
    }
    dict for {id pane} $panes {
        if {$id != $selected && [dict get $pane name] eq $pane_name} {
            set message "Pane names must be unique."
            return 0
        }
        if {$id != $selected && $app_id ne "" && [dict get $pane app] eq $app_id} {
            set message "Use a distinct application ID for each populated pane."
            return 0
        }
    }
    if {($command eq "") != ($app_id eq "") ||
        ($app_id ne "" && ![valid_name $app_id])} {
        set message "Provide both a command and a simple app ID, or leave both blank for an empty pane."
        return 0
    }
    if {[dict exists $::draft::existing $selected] &&
        [dict get $::draft::existing $selected empty] ne "true" && $command ne ""} {
        set message "This pane already contains applications. Launch assignments are for empty panes."
        return 0
    }
    dict set panes $selected name $pane_name
    dict set panes $selected app $app_id
    dict set panes $selected command $command
    return 1
}

proc draft::select {id} {
    variable busy
    if {$busy || ![save_pane]} { return }
    variable selected
    set selected $id
    load_pane
    draw
}

proc draft::load_pane {} {
    variable panes
    variable selected
    variable pane_name
    variable app_id
    variable command
    set pane [dict get $panes $selected]
    set pane_name [dict get $pane name]
    set app_id [dict get $pane app]
    set command [dict get $pane command]
    if {[winfo exists .draft.edit.app_id]} {
        set state [expr {[dict exists $::draft::existing $selected] &&
            [dict get $::draft::existing $selected empty] ne "true" ? "disabled" : "normal"}]
        .draft.edit.app_id configure -state $state
        .draft.edit.command configure -state $state
    }
}

proc draft::split {edge} {
    variable busy
    if {$busy || ![save_pane]} { return }
    variable columns
    variable panes
    variable selected
    variable nextid
    variable splits
    variable history
    lappend history [list $columns $panes $selected $nextid $splits]
    set new [incr nextid]
    dict set panes $new [dict create name pane-$new app {} command {}]
    lappend splits [list $selected $edge $new]
    set ci 0
    foreach column $columns {
        set ri 0
        foreach row [dict get $column rows] {
            if {[dict get $row id] != $selected} { incr ri; continue }
            if {$edge in {left right}} {
                set weight [expr {[dict get $column weight]/2.0}]
                dict set column weight $weight
                lset columns $ci $column
                set fresh [dict create weight $weight rows [list [dict create id $new weight 1.0]]]
                set at [expr {$ci+($edge eq "right")}]
                set columns [linsert $columns $at $fresh]
            } else {
                set weight [expr {[dict get $row weight]/2.0}]
                dict set row weight $weight
                set rows [dict get $column rows]
                lset rows $ri $row
                set at [expr {$ri+($edge eq "down")}]
                dict set column rows [linsert $rows $at [dict create id $new weight $weight]]
                lset columns $ci $column
            }
            set selected $new
            load_pane
            draw
            return
        }
        incr ci
    }
}

proc draft::undo {} {
    variable history
    variable busy
    if {$busy || ![llength $history]} { return }
    variable columns
    variable panes
    variable selected
    variable nextid
    variable splits
    lassign [lindex $history end] columns panes selected nextid splits
    set history [lrange $history 0 end-1]
    load_pane
    draw
}

proc draft::update_undo {} {
    if {[winfo exists .draft.header.undo]} {
        .draft.header.undo configure -state [expr {
            !$::draft::busy && [llength $::draft::history] ? "normal" : "disabled"}]
    }
}

proc draft::draw {} {
    if {![winfo exists .draft.canvas]} { return }
    update_undo
    variable columns
    variable panes
    variable selected
    set c .draft.canvas
    $c delete all
    set width [expr {max(100,[winfo width $c])-32.0}]
    set height [expr {max(100,[winfo height $c])-32.0}]
    set x 16
    foreach column $columns {
        set w [expr {$width*[dict get $column weight]}]
        set y 16
        foreach row [dict get $column rows] {
            set id [dict get $row id]
            set h [expr {$height*[dict get $row weight]}]
            set pane [dict get $panes $id]
            set label [dict get $pane name]
            set app [dict get $pane app]
            if {[dict exists $pane summary]} {
                append label "\n" [dict get $pane summary]
            } else { append label "\n" [expr {$app eq "" ? "(empty)" : $app}] }
            set tag pane$id
            $c create rectangle $x $y [expr {$x+$w}] [expr {$y+$h}] \
                -fill [expr {$id == $selected ? "#c4e1ee" : "#eeeeee"}] \
                -outline #555555 -tags $tag
            if {$w > 45 && $h > 35} {
                $c create text [expr {$x+$w/2}] [expr {$y+$h/2}] \
                    -text $label -width [expr {$w-12}] -tags $tag
            }
            $c bind $tag <Button-1> [list draft::select $id]
            set y [expr {$y+$h}]
        }
        set x [expr {$x+$w}]
    }
}

proc draft::quote {text} {
    return "\"[string map [list \\ \\\\ \" \\\" \n \\n \r \\r \t \\t] $text]\""
}

# Keep construction history rather than guessing splits from rectangles.
# The same command list is used by Export and Create.
proc draft::commands {} {
    variable name
    variable panes
    variable splits
    if {![save_pane]} { error $::draft::message }
    if {$::draft::edit_id ne ""} { return [edit_commands] }
    if {![valid_name $name]} { error "Choose a simple container name starting with a letter." }
    set result [list "window-container -E -N $name -B [dict get $panes 1 name]"]
    foreach split $splits {
        lassign $split source edge target
        lappend result "window-container -G $name -b [dict get $panes $source name] -E -e $edge -B [dict get $panes $target name]"
    }
    dict for {id pane} $panes {
        if {[dict get $pane command] eq ""} { continue }
        set dest [dict get $pane name]
        lappend result [format {rule -g -T on-map -n designer-%s-%s -s %%%s script {
    window-container -G %s -b %s -s "##{self.id}" -a
}} $name $dest [dict get $pane app] $name $dest]
    }
    dict for {id pane} $panes {
        if {[dict get $pane command] ne ""} {
            lappend result "exec [quote [dict get $pane command]]"
        }
    }
    return $result
}

proc draft::export {} {
    variable message
    if {[catch {commands} commands]} { set message $commands; return }
    if {[winfo exists .draft.export]} {
        focus .draft.export.path
        return
    }
    set ::draft::export_path [file join [pwd] "$::draft::name.conf"]
    ttk::frame .draft.export -padding 8
    ttk::label .draft.export.label -text "Export file"
    ttk::entry .draft.export.path -textvariable draft::export_path
    ttk::button .draft.export.save -text Save -command draft::save_export
    ttk::button .draft.export.cancel -text Cancel -command {destroy .draft.export}
    pack .draft.export.label -side left -padx 4
    pack .draft.export.cancel .draft.export.save -side right -padx 4
    pack .draft.export.path -side left -fill x -expand true
    pack .draft.export -before .draft.status -fill x
    bind .draft.export.path <Return> {draft::save_export; break}
    bind .draft.export.path <Escape> {destroy .draft.export; break}
    focus .draft.export.path
    set message "Choose a new file; existing files will not be overwritten."
}

proc draft::save_export {} {
    variable message
    if {$::draft::busy} { return }
    if {[catch {commands} commands]} { set message $commands; return }
    set path $::draft::export_path
    if {[catch {
        set f [::open $path {WRONLY CREAT EXCL}]
        try {
            puts $f "# Generated by cowcontainers.\n# Client minimum sizes may enlarge this layout.\n"
            puts $f [join $commands "\n\n"]
        } finally { close $f }
    } error]} { set message $error; return }
    destroy .draft.export
    set message "Exported $path; nothing has been sent to CoW."
}

proc draft::lock {value} {
    variable busy
    set busy $value
    foreach frame {.draft.header .draft.edit .draft.actions} {
        foreach widget [winfo children $frame] {
            catch {$widget configure -state [expr {$value ? "disabled" : "normal"}]}
        }
    }
    if {!$value} {
        load_pane
        if {$::draft::edit_id ne ""} { .draft.header.name configure -state disabled }
    }
    update_undo
}

proc draft::create {} {
    variable queue
    variable launches
    variable message
    if {$::draft::uncertain} {
        set message "Some changes may already be applied. Close this draft and load the live layout again."
        return
    }
    if {[catch {commands} queue]} { set message $queue; return }
    set launches {}
    set setup {}
    foreach command $queue {
        if {[string match {exec *} $command]} {
            lappend launches $command
        } else { lappend setup $command }
    }
    set queue $setup
    lock 1
    set message "Checking the live layout…"
    if {$::draft::edit_id ne ""} {
        fetch draft::apply_checked
    } else { viewer::request {show -a container} draft::checked }
}

proc draft::checked {ok data} {
    if {!$ok} { failed $data; return }
    foreach container $data {
        if {[dict get $container name] eq $::draft::name} {
            failed "That container already exists. Choose another name; nothing was changed."
            return
        }
    }
    next 1 {}
}

proc draft::failed {error} {
    lock 0
    set ::draft::message $error
}

proc draft::next {ok data} {
    variable queue
    variable launches
    variable message
    if {!$ok} {
        set ::draft::uncertain 1
        failed "Stopped: $data. Earlier successful commands remain applied."
        viewer::schedule
        return
    }
    if {[llength $queue]} {
        set command [lindex $queue 0]
        set queue [lrange $queue 1 end]
        set message "Applying $::draft::name…"
        viewer::request [list $command] draft::next
    } elseif {[llength $launches]} {
        set ::draft::ready_attempts 0
        viewer::request {show -a pane} draft::ready
    } else {
        set message "Reading back the applied layout…"
        fetch draft::applied
        viewer::schedule
    }
}

proc draft::ready {ok data} {
    if {!$ok} { set ::draft::uncertain 1; failed $data; return }
    set count 0
    foreach pane $data {
        if {($::draft::edit_id ne "" ?
            [dict get $pane container_id] eq $::draft::edit_id :
            [dict get $pane container_name] eq $::draft::name) &&
            [dict get $pane active_window_id] ni {{} null}} { incr count }
    }
    if {$count != [dict size $::draft::panes]} {
        if {[incr ::draft::ready_attempts] >= 40} {
            set ::draft::uncertain 1
            failed "Layout created, but panes did not map. Applications were not launched."
        } else { after 250 {viewer::request {show -a pane} draft::ready} }
        return
    }
    set ::draft::queue $::draft::launches
    set ::draft::launches {}
    next 1 {}
}

proc draft::open {} {
    if {[winfo exists .draft]} { raise .draft; return }
    variable panes
    variable columns
    variable selected
    variable nextid
    variable splits
    variable history
    variable busy
    variable message
    set busy 0
    set ::draft::edit_id ""
    set ::draft::existing {}
    set ::draft::baseline {}
    set ::draft::uncertain 0
    set message "Select a pane, then add a column or row. All changes are local."
    set selected 1
    set nextid 1
    set splits {}
    set history {}
    set panes [dict create 1 [dict create name pane-1 app {} command {}]]
    set columns [list [dict create weight 1.0 rows [list [dict create id 1 weight 1.0]]]]
    load_pane
    toplevel .draft
    wm title .draft "CoW — draft container"
    wm geometry .draft 820x580
    wm minsize .draft 660 460
    wm protocol .draft WM_DELETE_WINDOW {
        if {!$::draft::busy} {destroy .draft}
    }
    ttk::frame .draft.header -padding 8
    ttk::label .draft.header.label -text "Container name"
    ttk::entry .draft.header.name -textvariable draft::name
    pack .draft.header.label .draft.header.name -side left -padx 4
    ttk::button .draft.header.undo -text "Undo draft split" -command draft::undo -state disabled
    pack .draft.header.undo -side right
    pack .draft.header -fill x
    canvas .draft.canvas -background #fafafa -highlightthickness 0
    pack .draft.canvas -fill both -expand true
    bind .draft.canvas <Configure> {draft::draw}
    ttk::frame .draft.edit -padding 8
    set row 0
    foreach {field label} {pane_name {Pane name} app_id {Application ID} command {Launch command}} {
        ttk::label .draft.edit.l$field -text $label
        ttk::entry .draft.edit.$field -textvariable draft::$field
        grid .draft.edit.l$field -row $row -column 0 -sticky w -padx 4 -pady 3
        grid .draft.edit.$field -row $row -column 1 -sticky ew -padx 4 -pady 3
        incr row
    }
    grid columnconfigure .draft.edit 1 -weight 1
    pack .draft.edit -fill x
    ttk::label .draft.hint -padding 8 -wraplength 780 -text \
        "Leave app ID and command blank for an empty pane. Example: app ID work-shell, command foot -a work-shell. IDs must match the launched applications. Left/right adds a column; above/below splits its selected row."
    pack .draft.hint -fill x
    ttk::frame .draft.actions -padding 8
    foreach {edge label} {left Left right Right up Above down Below} {
        ttk::button .draft.actions.$edge -text "Add $label" -command [list draft::split $edge]
        pack .draft.actions.$edge -side left -padx 2
    }
    ttk::button .draft.actions.apply -text "Update pane" -command {if {[draft::save_pane]} {draft::draw}}
    pack .draft.actions.apply -side left -padx 2
    ttk::button .draft.actions.create -text "Create in CoW" -command draft::create
    ttk::button .draft.actions.export -text "Export…" -command draft::export
    pack .draft.actions.create .draft.actions.export -side right -padx 2
    pack .draft.actions -fill x
    ttk::label .draft.status -textvariable draft::message -padding 8 -wraplength 780
    pack .draft.status -fill x
}
