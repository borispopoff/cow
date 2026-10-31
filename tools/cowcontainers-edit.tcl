proc draft::fetch {callback} { viewer::request {show containers} $callback }
proc draft::find_container {snapshot id} {
    foreach c [dict get $snapshot container] { if {[dict get $c id] eq $id} { return $c } }
    error "The container no longer exists."
}
proc draft::edit {} {
    if {[winfo exists .draft]} { set ::draft::message "Close this draft before editing another layout."; raise .draft; return }
    if {$::viewer::selected ne {}} { fetch [list draft::loaded $::viewer::selected] }
}
proc draft::loaded {id ok snapshot} {
    if {[winfo exists .draft]} {
        set ::draft::message "A draft was opened while loading; its changes have been kept."
        return
    }
    if {!$ok} { set ::viewer::message $snapshot; return }
    if {[catch {import $snapshot $id} error]} { set ::viewer::message $error }
}
proc draft::import {snapshot id} {
    set container [find_container $snapshot $id]
    if {![dict exists $container layout] || ![dict exists $container edit_token]} { error "This session needs a CoW build with container editing support." }
    if {[dict get $container attached]} { error "This layout belongs to a module; edit its module configuration." }
    if {[dict get $container name] eq {}} { error "Name this container in the viewer before editing it." }
    set panes {}; set existing {}
    foreach p [dict get $snapshot pane] {
        if {[dict get $p container_id] ne $id} { continue }
        set pid [dict get $p id]
        set name [dict get $p name]
        if {$name eq {}} { set name pane-$pid }
        dict set panes $pid [dict create name $name app {} command {} window {} summary "[dict get $p tab_count] tabs"]
        dict set existing $pid [dict create empty [dict get $p empty]]
    }
    set tree [dict get $container layout]
    layout::validate $tree $panes
    if {![winfo exists .draft]} { open }
    set ::draft::panes $panes; set ::draft::tree $tree
    set ::draft::existing $existing; set ::draft::edit_id $id
    set ::draft::original_name [dict get $container name]
    set ::draft::name $::draft::original_name
    set ::draft::token [dict get $container edit_token]
    set ::draft::selected [lindex [layout::leaves $tree] 0]
    set ::draft::nextid [lindex [lsort -integer [dict keys $panes]] end]
    set ::draft::history {}; set ::draft::future {}; set ::draft::uncertain 0
    set ::draft::saved [state]
    set ::draft::queue {}; set ::draft::inflight {}
    load_pane; lock 0
    set ::draft::message "Editing locally. Apply keeps existing windows; only empty panes may be removed."
}
proc draft::applied {ok snapshot} {
    if {!$ok} { set ::draft::uncertain 1; failed $snapshot; return }
    set id $::draft::edit_id
    if {$id eq {}} {
        foreach c [dict get $snapshot container] {
            if {[dict get $c name] eq $::draft::name} { set id [dict get $c id]; break }
        }
    }
    if {[catch {import $snapshot $id} error]} { set ::draft::uncertain 1; failed "Commands completed, but read-back failed: $error"
    } else { set ::draft::message "Applied and read back. Undo history now starts from the live layout." }
}
proc draft::reload {} {
    if {$::draft::busy} { return }
    if {[dirty] && [tk_messageBox -parent .draft -type yesno -message "Discard local changes and reload the live layout?"] ne "yes"} { return }
    lock 1
    fetch draft::reloaded
}
proc draft::reloaded {ok snapshot} {
    if {!$ok} { failed $snapshot; return }
    set id $::draft::edit_id
    if {$id eq {}} {
        foreach c [dict get $snapshot container] {
            if {[dict get $c name] eq $::draft::name} { set id [dict get $c id]; break }
        }
    }
    if {$id eq {}} {
        lock 0
        set ::draft::uncertain 0
        set ::draft::message "No live container with this name. The draft is kept and can be applied again."
    } elseif {[catch {import $snapshot $id} error]} { failed $error }
}
proc draft::copy_layout {} {
    if {$::draft::busy || ![save_pane]} { return }
    # Keep the complete split tree and shares, but leave live clients alone.
    set ::draft::existing {}; set ::draft::edit_id {}; set ::draft::token {}
    set ::draft::original_name {}; append ::draft::name -copy
    dict for {id pane} $::draft::panes {
        dict set pane window {}
        if {[dict exists $pane summary]} { dict unset pane summary }
        dict set ::draft::panes $id $pane
    }
    set ::draft::history {}; set ::draft::future {}; set ::draft::uncertain 0
    load_pane; draw
    set ::draft::message "Copied the complete layout and proportions. Running windows stay in the original container."
}
proc draft::save {} {
    if {$::draft::busy || ![save_pane]} { return }
    set path [tk_getSaveFile -parent .draft -defaultextension .cowdraft -initialfile "$::draft::name.cowdraft"]
    if {$path eq {}} { return }
    set data [dict create version 1 state [state]]
    foreach key {existing edit_id original_name token} { dict set data $key [set ::draft::$key] }
    if {[catch {write_file $path $data} error]} { set ::draft::message $error; return }
    set ::draft::saved [state]; set ::draft::path $path
    set ::draft::message "Saved draft to $path. No commands sent."
}
proc draft::write_file {path data} {
    # Rename a complete temporary file so a failed write keeps the old file.
    set ch [file tempfile temporary [file join [file dirname $path] .cowdraft-XXXXXX]]
    try {
        fconfigure $ch -encoding utf-8 -translation lf
        puts $ch $data
        ::close $ch
        file rename -force $temporary $path
    } on error {message options} {
        catch {::close $ch}; catch {file delete $temporary}
        return -options $options $message
    }
}
proc draft::decode {data} {
    if {[dict get $data version] != 1} { error "Unsupported draft version." }
    set state [dict get $data state]
    if {[lsort [dict keys $state]] ne [lsort {panes tree name selected nextid}]} { error "Invalid draft fields." }
    layout::validate [dict get $state tree] [dict get $state panes]
    if {![dict exists $state panes [dict get $state selected]] ||
        ![string is integer -strict [dict get $state nextid]] ||
        [dict get $state nextid] < [lindex [lsort -integer [dict keys [dict get $state panes]]] end]} { error "Invalid draft selection." }
    foreach key {existing edit_id original_name token} { dict get $data $key }
    dict for {id value} [dict get $data existing] {
        if {![string is integer -strict $id] || ![string is boolean -strict [dict get $value empty]]} { error "Invalid existing pane." }
    }
    return $data
}
proc draft::load {} {
    if {$::draft::busy} { return }
    if {[dirty] && [tk_messageBox -parent .draft -type yesno -message "Replace this draft? Unsaved changes will be lost."] ne "yes"} { return }
    set path [tk_getOpenFile -parent .draft -filetypes {{{CoW drafts} {.cowdraft}} {{All files} *}}]
    if {$path eq {}} { return }
    if {[catch {
        set ch [::open $path r]
        try {
            fconfigure $ch -encoding utf-8
            set raw [read $ch 1048577]
            if {[string length $raw] > 1048576} { error "Draft exceeds 1 MiB." }
            set data [decode $raw]
        } finally { ::close $ch }
    } error]} { set ::draft::message $error; return }
    foreach key {existing edit_id original_name token} { set ::draft::$key [dict get $data $key] }
    set ::draft::history {}; set ::draft::future {}; set ::draft::uncertain 0
    restore [dict get $data state]
    set ::draft::saved [state]; set ::draft::path $path
    set ::draft::message "Loaded $path. Apply will check that the original live layout still matches."
}
proc draft::export {} {
    if {$::draft::busy || [catch {commands} commands]} {
        if {[info exists commands]} { set ::draft::message $commands }; return
    }
    set path [tk_getSaveFile -parent .draft -defaultextension .conf -initialfile "$::draft::name.conf"]
    if {$path eq {}} { return }
    if {[catch {write_file $path "# Generated by cowcontainers.\n[join $commands \n\n]"} error]} { set ::draft::message $error; return }
    set ::draft::message "Exported $path. Existing-layout exports target this session's pane IDs; Copy as new produces a standalone layout."
}
