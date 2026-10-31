# Local editor state is separate from the live layout. Only Apply writes to CoW.
namespace eval draft {
    variable panes {}; variable tree {}; variable selected 1; variable nextid 1
    variable name work; variable pane_name pane-1; variable app_id {}; variable command {}
    variable window {}; variable share 50; variable ancestor 0; variable history {}; variable future {}
    variable existing {}; variable edit_id {}; variable original_name {}; variable token {}
    variable busy 0; variable uncertain 0; variable queue {}; variable completed {}
    variable message {}; variable saved {}; variable path {}; variable swap_target {}
}
proc draft::quote {s} {
    return "\"[string map [list \\ \\\\ \" \\\" \$ \\$ \n \\n \r \\r \t \\t] $s]\""
}
# Script arguments use literal pieces so names cannot become expressions.
proc draft::literal {s} { return "'[string map [list ' {'"'"'}] $s]'" }
proc draft::state {} {
    set result {}
    foreach key {panes tree name selected nextid} { dict set result $key [set ::draft::$key] }
    return $result
}
proc draft::restore {state} {
    dict for {key value} $state { set ::draft::$key $value }
    load_pane
    draw
}
proc draft::remember {} {
    lappend ::draft::history [state]
    set ::draft::future {}
}
proc draft::dirty {} {
    set current [state]
    if {[winfo exists .draft.header.name]} { dict set current name [.draft.header.name get] }
    if {$::draft::selected ne {} && [dict exists $::draft::panes $::draft::selected]} {
        foreach {key var} {name pane_name app app_id command command window window} {
            dict set current panes $::draft::selected $key [set ::draft::$var]
        }
    }
    foreach key {selected nextid} { dict unset current $key }
    set saved $::draft::saved
    foreach key {selected nextid} { if {[dict exists $saved $key]} { dict unset saved $key } }
    return [expr {$current ne $saved}]
}
proc draft::save_pane {} {
    if {[winfo exists .draft.header.name] && [.draft.header.name get] ne $::draft::name} {
        remember
        set ::draft::name [.draft.header.name get]
    }
    if {$::draft::selected eq {}} { return 1 }
    set id $::draft::selected
    set pane [dict get $::draft::panes $id]
    set candidate $pane
    foreach {key var} {name pane_name app app_id command command window window} {
        dict set candidate $key [set ::draft::$var]
    }
    if {[dict get $candidate name] eq {} || [string length [dict get $candidate name]] > 255} {
        set ::draft::message "Give the pane a name (up to 255 characters)."; return 0
    }
    dict for {other value} $::draft::panes {
        if {$other != $id && [dict get $value name] eq [dict get $candidate name]} {
            set ::draft::message "Pane names must be unique."; return 0
        }
    }
    if {($::draft::command eq {}) != ($::draft::app_id eq {})} {
        set ::draft::message "Launch commands need an application ID; leave both blank for an empty pane."; return 0
    }
    if {$::draft::app_id ne {} && ![regexp {^[A-Za-z0-9_.-]+$} $::draft::app_id]} {
        set ::draft::message "Use an exact application ID containing letters, digits, dots, underscores or hyphens."; return 0
    }
    dict for {other value} $::draft::panes {
        if {$other != $id && $::draft::app_id ne {} && [dict get $value app] eq $::draft::app_id} {
            set ::draft::message "Launch assignments need distinct application IDs."; return 0
        }
    }
    if {$::draft::window ne {} && $::draft::command ne {}} {
        set ::draft::message "Choose a running window or a launch command, not both."; return 0
    }
    if {$candidate ne $pane} { remember; dict set ::draft::panes $id $candidate }
    return 1
}
proc draft::load_pane {} {
    if {![dict exists $::draft::panes $::draft::selected]} { return }
    set pane [dict get $::draft::panes $::draft::selected]
    foreach {key var} {name pane_name app app_id command command window window} { set ::draft::$var [dict get $pane $key] }
    set ::draft::ancestor 0
    load_share
}
proc draft::split_path {} {
    set path [layout::path $::draft::tree $::draft::selected]
    if {![llength $path]} { return {} }
    if {![string is integer -strict $::draft::ancestor] || $::draft::ancestor < 0 || $::draft::ancestor >= [llength $path]} { error "Choose an ancestor split." }
    return [lrange $path 0 [expr {[llength $path]-2-$::draft::ancestor}]]
}
proc draft::load_share {} {
    set path [split_path]
    set node [dict get $::draft::tree {*}$path]
    set ::draft::share [expr {[dict exists $node share] ? [dict get $node share]/100.0 : 50}]
}

proc draft::select {id} {
    if {$::draft::busy || ![save_pane]} { return }
    set ::draft::selected $id
    load_pane
    draw
}
proc draft::split {edge} {
    if {$::draft::busy || ![save_pane]} { return }
    if {[dict size $::draft::panes] >= 256} { set ::draft::message "Maximum 256 panes."; return }
    remember
    set id [incr ::draft::nextid]
    dict set ::draft::panes $id [dict create name pane-$id app {} command {} window {}]
    set old [dict create pane $::draft::selected]
    set fresh [dict create pane $id]
    set branch [dict create axis [expr {$edge in {left right} ? "horizontal" : "vertical"}] share 5000]
    dict set branch first [expr {$edge in {left up} ? $fresh : $old}]
    dict set branch second [expr {$edge in {left up} ? $old : $fresh}]
    set ::draft::tree [layout::replace $::draft::tree $::draft::selected $branch]
    set ::draft::selected $id
    load_pane; draw
}
proc draft::remove {} {
    if {$::draft::busy || ![save_pane]} { return }
    set id $::draft::selected
    if {[dict size $::draft::panes] == 1} { set ::draft::message "Keep at least one pane."; return }
    if {[dict exists $::draft::existing $id] && ![dict get $::draft::existing $id empty]} {
        set ::draft::message "Move this pane's applications elsewhere before removing it."; return
    }
    remember
    set ::draft::tree [layout::remove $::draft::tree $id]
    dict unset ::draft::panes $id
    set ::draft::selected [lindex [layout::leaves $::draft::tree] 0]
    load_pane; draw
}
proc draft::resize {} {
    if {$::draft::busy || ![save_pane]} { return }
    if {![regexp {^[0-9]+(\.[0-9]+)?$} $::draft::share] || $::draft::share < 0.01 || $::draft::share > 99.99} {
        set ::draft::message "First-child share must be between 0.01 and 99.99 percent."; return
    }
    if {[dict exists $::draft::tree pane]} { return }
    if {[catch {split_path} path]} { set ::draft::message $path; return }
    remember
    dict set ::draft::tree {*}$path share [expr {int(round($::draft::share*100))}]
    draw
}
proc draft::swap {} {
    if {$::draft::busy || ![save_pane]} { return }
    set target $::draft::swap_target
    if {![dict exists $::draft::panes $target] || $target == $::draft::selected} { set ::draft::message "Choose a different pane ID to swap."; return }
    remember
    set t [layout::replace $::draft::tree $::draft::selected [dict create pane temporary]]
    set t [layout::replace $t $target [dict create pane $::draft::selected]]
    set ::draft::tree [layout::replace $t temporary [dict create pane $target]]
    draw
}
proc draft::undo {} {
    if {$::draft::busy || ![save_pane] || ![llength $::draft::history]} { return }
    lappend ::draft::future [state]
    set previous [lindex $::draft::history end]
    set ::draft::history [lrange $::draft::history 0 end-1]
    restore $previous
}
proc draft::redo {} {
    if {$::draft::busy || ![save_pane] || ![llength $::draft::future]} { return }
    lappend ::draft::history [state]
    set next [lindex $::draft::future end]
    set ::draft::future [lrange $::draft::future 0 end-1]
    restore $next
}
proc draft::rename {} {
    if {$::draft::busy} { return }
    set next [.draft.header.name get]
    if {$next ne $::draft::name} { remember; set ::draft::name $next }
    draw
}
proc draft::draw {} {
    if {![winfo exists .draft]} { return }
    set c .draft.canvas
    $c delete all
    set boxes [layout::boxes $::draft::tree 16 16 [expr {max(100,[winfo width $c])-32}] [expr {max(100,[winfo height $c])-32}]]
    dict for {id box} $boxes {
        lassign $box x y w h
        set tag pane$id
        $c create rectangle $x $y [expr {$x+$w}] [expr {$y+$h}] -fill [expr {$id == $::draft::selected ? "#c4e1ee" : "#eeeeee"}] -outline #555 -tags $tag
        set pane [dict get $::draft::panes $id]
        set label "[dict get $pane name] (#$id)"
        if {[dict exists $pane summary]} { append label "\n" [dict get $pane summary] }
        if {[dict get $pane app] ne {}} { append label "\n" [dict get $pane app] }
        if {$w > 45 && $h > 35} { $c create text [expr {$x+$w/2}] [expr {$y+$h/2}] -text $label -width [expr {$w-12}] -tags $tag }
        $c bind $tag <Button-1> [list draft::select $id]
    }
    .draft.header.undo configure -state [expr {!$::draft::busy && [llength $::draft::history] ? "normal" : "disabled"}]
    .draft.header.redo configure -state [expr {!$::draft::busy && [llength $::draft::future] ? "normal" : "disabled"}]
    .draft.edit.swap configure -values [dict keys $::draft::panes]
    set ancestors {}
    for {set i 0} {$i < [llength [layout::path $::draft::tree $::draft::selected]]} {incr i} { lappend ancestors $i }
    .draft.edit.ancestor configure -values $ancestors
    if {[focus] ne ".draft.header.name" && [.draft.header.name get] ne $::draft::name} {
        .draft.header.name delete 0 end; .draft.header.name insert 0 $::draft::name
    }
}
proc draft::commands {{guard 0}} {
    if {![save_pane]} { error $::draft::message }
    layout::validate $::draft::tree $::draft::panes
    if {$::draft::name eq {}} { error "Give the container a name." }
    set result {}
    set target [expr {$::draft::edit_id eq {} ? $::draft::name : $::draft::original_name}]
    set base "window-container -G [quote $target]"
    if {$::draft::edit_id eq {}} {
        set first [lindex [layout::leaves $::draft::tree] 0]
        lappend result "window-container -E -N [quote $target] -B [quote [dict get $::draft::panes $first name]]"
    }
    set command "$base -L [quote [layout::json $::draft::tree $::draft::panes $::draft::existing]]"
    if {$guard && $::draft::edit_id ne {}} { append command " -j [quote $::draft::token]" }
    lappend result $command
    if {$target ne $::draft::name} { lappend result "$base -N [quote $::draft::name]" }
    set base "window-container -G [quote $::draft::name]"
    dict for {id pane} $::draft::panes {
        if {[dict get $pane window] ne {}} {
            lappend result "$base -b [quote [dict get $pane name]] -s [quote #[dict get $pane window]] -a"
        }
        if {[dict get $pane command] ne {}} {
            set rule "designer-[string map {\" _ \n _ { } _} $::draft::name]-$id"
            lappend result "rule -g -T on-map -n [quote $rule] -s [quote %[dict get $pane app]] script \{\n    window-container -G [literal $::draft::name] -b [literal [dict get $pane name]] -s \"##\{self.id\}\" -a\n\}"
        }
    }
    dict for {id pane} $::draft::panes {
        if {[dict get $pane command] ne {}} { lappend result "exec [quote [dict get $pane command]]" }
    }
    return $result
}
proc draft::lock {busy} {
    set ::draft::busy $busy
    foreach frame {.draft.header .draft.edit .draft.actions .draft.files} {
        foreach widget [winfo children $frame] { catch {$widget configure -state [expr {$busy ? "disabled" : "normal"}]} }
    }
    if {!$busy} {
        .draft.edit.ancestor configure -state readonly
        .draft.edit.swap configure -state readonly
    }
    .draft.files.cancel configure -state [expr {$busy ? "normal" : "disabled"}]
    draw
}
proc draft::create {} {
    if {$::draft::busy} { return }
    if {$::draft::uncertain} { set ::draft::message "Reload the live layout before applying again. The command log shows what completed."; return }
    if {[catch {commands 1} ::draft::queue]} { set ::draft::message $::draft::queue; return }
    set ::draft::completed {}; set ::draft::inflight {}
    lock 1
    set ::draft::message "Checking the live layout…"
    fetch draft::checked
}
proc draft::checked {ok snapshot} {
    if {!$ok} { failed $snapshot; return }
    if {$::draft::edit_id ne {}} {
        if {[catch {find_container $snapshot $::draft::edit_id} c] || [dict get $c edit_token] ne $::draft::token} {
            failed "The layout changed. Save your draft if needed, then reload the live layout."; return
        }
    } else {
        foreach c [dict get $snapshot container] {
            if {[dict get $c name] eq $::draft::name} { failed "That container already exists; choose another name."; return }
        }
    }
    next 1 {}
}
proc draft::failed {error} {
    if {![winfo exists .draft]} { return }
    lock 0
    set ::draft::message $error
}
proc draft::next {ok data} {
    if {![winfo exists .draft]} { return }
    if {!$ok} {
        set ::draft::uncertain 1
        failed "Stopped: $data Earlier completed commands remain applied. Reload before retrying."
        viewer::schedule; return
    }
    if {[info exists ::draft::inflight] && $::draft::inflight ne {}} {
        lappend ::draft::completed $::draft::inflight
        .draft.log insert end "OK: $::draft::inflight\n"
        set ::draft::inflight {}
    }
    if {[llength $::draft::queue]} {
        set command [lindex $::draft::queue 0]
        # Empty placeholders need a manage cycle before attaching clients.
        if {[string match {exec *} $command] || [string match {* -s * -a} $command]} {
            set ::draft::ready_attempts 0
            fetch draft::ready
        } else { send_next }
    } else {
        set ::draft::ready_attempts 0
        fetch draft::ready
    }
}
proc draft::send_next {} {
    set ::draft::inflight [lindex $::draft::queue 0]
    set ::draft::queue [lrange $::draft::queue 1 end]
    .draft.log insert end "Sending: $::draft::inflight\n"
    .draft.log see end
    viewer::request [list $::draft::inflight] draft::next
}
proc draft::ready {ok snapshot} {
    if {!$::draft::busy} { return }
    if {!$ok} { next 0 $snapshot; return }
    set ready {}
    foreach p [dict get $snapshot pane] {
        if {[dict get $p container_name] eq $::draft::name && [dict get $p active_window_id] ni {{} null}} { lappend ready [dict get $p name] }
    }
    set missing 0
    dict for {id p} $::draft::panes { if {[dict get $p name] ni $ready} { set missing 1 } }
    if {!$missing} {
        if {[llength $::draft::queue]} { send_next } else { applied 1 $snapshot; viewer::schedule }
    } elseif {[incr ::draft::ready_attempts] >= 40} { next 0 "Panes did not become ready. Applications were not launched."
    } else { set ::draft::retry [after 250 {draft::fetch draft::ready}] }
}
proc draft::cancel {} {
    if {[info exists ::draft::retry]} { after cancel $::draft::retry }
    set ::draft::queue {}
    set ::draft::uncertain 1
    transport::cancel_all
    failed "Cancelled. Submitted commands may have completed; reload before retrying."
}
proc draft::close {} {
    if {$::draft::busy} { return }
    if {[dirty] && [tk_messageBox -parent .draft -type yesno -icon question -message "Discard unsaved draft changes?"] ne "yes"} { return }
    destroy .draft
}
proc draft::open {} {
    if {[winfo exists .draft]} { raise .draft; return }
    foreach {key value} {busy 0 uncertain 0 edit_id {} existing {} original_name {} token {} history {} future {} nextid 1 selected 1 name work path {}} { set ::draft::$key $value }
    set ::draft::panes [dict create 1 [dict create name pane-1 app {} command {} window {}]]
    set ::draft::tree [dict create pane 1]
    set ::draft::saved [state]
    load_pane
    toplevel .draft
    wm title .draft "CoW container editor"
    wm geometry .draft 940x780
    wm minsize .draft 780 650
    wm protocol .draft WM_DELETE_WINDOW draft::close
    ttk::frame .draft.header -padding 8
    ttk::label .draft.header.label -text "Container name"
    ttk::entry .draft.header.name
    bind .draft.header.name <FocusOut> {draft::rename}
    bind .draft.header.name <Return> {draft::rename}
    ttk::button .draft.header.undo -text Undo -command draft::undo
    ttk::button .draft.header.redo -text Redo -command draft::redo
    pack .draft.header.label .draft.header.name .draft.header.undo .draft.header.redo -side left -padx 4
    pack .draft.header -fill x
    canvas .draft.canvas -background #fafafa -highlightthickness 0
    pack .draft.canvas -fill both -expand true
    bind .draft.canvas <Configure> {draft::draw}
    ttk::frame .draft.edit -padding 8
    set row 0
    foreach {field label} {pane_name {Pane name} app_id {Application ID} command {Launch command} window {Running window ID}} {
        ttk::label .draft.edit.l$field -text $label
        ttk::entry .draft.edit.$field -textvariable draft::$field
        grid .draft.edit.l$field -row $row -column 0 -sticky w
        grid .draft.edit.$field -row $row -column 1 -sticky ew
        incr row
    }
    ttk::button .draft.edit.apps -text "Choose installed application…" -command {picker::open apps}
    ttk::button .draft.edit.windows -text "Choose running window…" -command {picker::open windows}
    grid .draft.edit.apps -row 4 -column 0; grid .draft.edit.windows -row 4 -column 1 -sticky w
    ttk::label .draft.edit.lshare -text "Parent split: first side (%)"
    ttk::spinbox .draft.edit.share -from 0.01 -to 99.99 -increment 1 -textvariable draft::share
    ttk::button .draft.edit.resize -text "Set proportion" -command draft::resize
    grid .draft.edit.lshare -row 5 -column 0; grid .draft.edit.share -row 5 -column 1 -sticky ew; grid .draft.edit.resize -row 5 -column 2
    ttk::combobox .draft.edit.swap -textvariable draft::swap_target -state readonly
    ttk::button .draft.edit.swapbutton -text "Swap with pane ID" -command draft::swap
    grid .draft.edit.swapbutton -row 6 -column 0; grid .draft.edit.swap -row 6 -column 1 -sticky ew
    ttk::label .draft.edit.lancestor -text "Split ancestor (0 = parent)"
    ttk::combobox .draft.edit.ancestor -textvariable draft::ancestor -state readonly
    bind .draft.edit.ancestor <<ComboboxSelected>> {draft::load_share}
    grid .draft.edit.lancestor -row 7 -column 0
    grid .draft.edit.ancestor -row 7 -column 1 -sticky ew
    grid columnconfigure .draft.edit 1 -weight 1
    pack .draft.edit -fill x
    ttk::frame .draft.actions -padding 8
    foreach {edge label} {left Left right Right up Above down Below} {
        ttk::button .draft.actions.$edge -text "Split $label" -command [list draft::split $edge]
        pack .draft.actions.$edge -side left -padx 2
    }
    foreach {id label action} {remove {Remove pane} draft::remove update {Update pane} {if {[draft::save_pane]} {draft::draw}} create Apply draft::create} {
        ttk::button .draft.actions.$id -text $label -command $action
        pack .draft.actions.$id -side left -padx 2
    }
    pack .draft.actions -fill x
    ttk::frame .draft.files -padding 8
    foreach {id label action} {save {Save draft…} draft::save load {Open draft…} draft::load export {Export config…} draft::export reload {Reload live} draft::reload copy {Copy as new} draft::copy_layout cancel Cancel draft::cancel} {
        ttk::button .draft.files.$id -text $label -command $action
        pack .draft.files.$id -side left -padx 2
    }
    pack .draft.files -fill x
    text .draft.log -height 5 -wrap word
    pack .draft.log -fill x
    ttk::label .draft.status -textvariable draft::message -padding 8 -wraplength 900
    pack .draft.status -fill x
    set ::draft::message "Changes stay local until Apply. Launch assignments need the actual application ID."
    lock 0
    bind .draft <Control-z> {draft::undo; break}
    bind .draft <Control-y> {draft::redo; break}
    bind .draft <Control-s> {draft::save; break}
}
