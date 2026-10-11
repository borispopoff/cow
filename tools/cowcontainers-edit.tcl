# Existing-layout editing uses stable pane IDs, never application titles.
# Snapshot queries are read-only; only Apply sends the queued edits.
proc draft::fetch {callback {topic container} {snapshot {}}} {
    viewer::request [list show -a $topic] [list draft::fetched $callback $topic $snapshot]
}

proc draft::fetched {callback topic snapshot ok data} {
    if {!$ok} { {*}$callback 0 $data; return }
    dict set snapshot $topic $data
    switch $topic {
        container { fetch $callback pane $snapshot }
        pane { fetch $callback window $snapshot }
        window { {*}$callback 1 $snapshot }
    }
}

proc draft::find_container {snapshot id} {
    foreach container [dict get $snapshot container] {
        if {[dict get $container id] eq $id} { return $container }
    }
    error "The container no longer exists."
}

# Ignore focus, titles and screen position; notice topology, sizes, pane
# properties and membership changes, including changes to inactive tabs.
proc draft::signature {snapshot id} {
    set container [find_container $snapshot $id]
    set result [list [dict get $container name] [dict get $container layout] \
        [dict get $container attached]]
    foreach key {width height} { lappend result [dict get $container frame $key] }
    set panes {}
    foreach pane [dict get $snapshot pane] {
        if {[dict get $pane container_id] ne $id} { continue }
        set row {}
        foreach key {id name empty hidden collapsed title_hidden zoom} {
            lappend row [dict get $pane $key]
        }
        lappend panes $row
    }
    lappend result [lsort -integer -index 0 $panes]
    set windows {}
    foreach window [dict get $snapshot window] {
        if {[dict get $window container_id] eq $id} {
            lappend windows [list [dict get $window id] [dict get $window pane_id]]
        }
    }
    lappend result [lsort -index 0 $windows]
    return $result
}

proc draft::layout_rows {node weight} {
    if {[dict exists $node pane]} {
        return [list [dict create id [dict get $node pane] weight $weight]]
    }
    if {[dict get $node axis] ne "vertical"} {
        error "This layout cannot be represented as columns and rows. Nothing was changed."
    }
    set share [expr {[dict get $node share]/10000.0}]
    return [concat [layout_rows [dict get $node first] [expr {$weight*$share}]] \
        [layout_rows [dict get $node second] [expr {$weight*(1-$share)}]]]
}

proc draft::layout_columns {node {weight 1.0}} {
    if {[dict exists $node pane] || [dict get $node axis] eq "vertical"} {
        return [list [dict create weight $weight rows [layout_rows $node 1.0]]]
    }
    set share [expr {[dict get $node share]/10000.0}]
    return [concat [layout_columns [dict get $node first] [expr {$weight*$share}]] \
        [layout_columns [dict get $node second] [expr {$weight*(1-$share)}]]]
}

proc draft::edit {} {
    if {[winfo exists .draft]} {
        set ::draft::message "Close this draft before loading a different layout; unsaved edits have been kept."
        raise .draft
        return
    }
    if {$::viewer::selected eq ""} { return }
    fetch [list draft::loaded $::viewer::selected]
}

proc draft::loaded {id ok snapshot} {
    if {!$ok} { set ::viewer::message $snapshot; return }
    # A draft may have been opened while the asynchronous query was running.
    if {[winfo exists .draft]} { return }
    if {[catch {import $snapshot $id} error]} { set ::viewer::message $error }
}

proc draft::import {snapshot id} {
    set container [find_container $snapshot $id]
    if {![dict exists $container layout]} {
        error "Deploy the updated CoW binary first: this session does not expose the split layout."
    }
    if {[dict get $container attached] eq "true"} {
        error "This container is managed by a module; edit its module configuration instead."
    }
    if {[dict get $container name] eq ""} {
        error "Give this container a name with window-container -N before editing it."
    }
    set columns [layout_columns [dict get $container layout]]
    set panes {}
    set existing {}
    foreach pane [dict get $snapshot pane] {
        if {[dict get $pane container_id] ne $id} { continue }
        set pid [dict get $pane id]
        set name [dict get $pane name]
        set label [expr {$name eq "" ? "pane-$pid" : $name}]
        set summary [expr {[dict get $pane empty] eq "true" ? "(empty)" :
            "[dict get $pane tab_count] application(s)"}]
        foreach flag {hidden collapsed} {
            if {[dict get $pane $flag] eq "true"} { append summary ", $flag" }
        }
        dict set panes $pid [dict create name $label app {} command {} summary $summary]
        dict set existing $pid [dict create name $name label $label empty [dict get $pane empty]]
    }
    foreach column $columns {
        foreach row [dict get $column rows] {
            if {![dict exists $panes [dict get $row id]]} {
                error "The layout changed while reading it. Refresh and try again."
            }
        }
    }
    set baseline [signature $snapshot $id]
    if {![winfo exists .draft]} { open }
    set ::draft::columns $columns
    set ::draft::panes $panes
    set ::draft::existing $existing
    set ::draft::baseline $baseline
    set ::draft::edit_id $id
    set ::draft::name [dict get $container name]
    set ::draft::selected [dict get [lindex [dict get [lindex $columns 0] rows] 0] id]
    set ::draft::nextid [lindex [lsort -integer [dict keys $panes]] end]
    set ::draft::splits {}
    set ::draft::history {}
    set ::draft::uncertain 0
    .draft.actions.create configure -text "Apply changes"
    wm title .draft "CoW — edit $::draft::name"
    .draft.actions.export configure -text "Export edits…"
    if {![winfo exists .draft.actions.copy]} {
        ttk::button .draft.actions.copy -text "Create as new…" -command draft::copy_layout
        pack .draft.actions.copy -side right -padx 2
    }
    lock 0
    draw
    set ::draft::message "Editing locally. Undo reverses unapplied splits only. Apply keeps existing applications and tabs; launch assignments are only for empty panes."
}

proc draft::target {pid} {
    if {[dict exists $::draft::existing $pid]} { return "#$pid" }
    return [dict get $::draft::panes $pid name]
}

proc draft::edit_commands {} {
    set base "window-container -G [quote $::draft::name]"
    set result {}
    dict for {pid pane} $::draft::panes {
        if {[dict exists $::draft::existing $pid] &&
            [dict get $pane name] ne [dict get $::draft::existing $pid label]} {
            lappend result "$base -b [quote #$pid] -B [quote [dict get $pane name]]"
        }
    }
    foreach split $::draft::splits {
        lassign $split source edge added
        lappend result "$base -b [quote [target $source]] -E -e $edge -B [quote [dict get $::draft::panes $added name]]"
    }
    dict for {pid pane} $::draft::panes {
        if {[dict get $pane command] eq ""} { continue }
        set dest [target $pid]
        lappend result [format {rule -g -T on-map -n designer-%s-%s -s %%%s script {
    window-container -G %s -b %s -s "##{self.id}" -a
}} $::draft::edit_id $pid [dict get $pane app] \
            [quote $::draft::name] [quote $dest]]
    }
    dict for {pid pane} $::draft::panes {
        if {[dict get $pane command] ne ""} {
            lappend result "exec [quote [dict get $pane command]]"
        }
    }
    return $result
}

proc draft::apply_checked {ok snapshot} {
    if {!$ok} { failed $snapshot; return }
    if {[catch {signature $snapshot $::draft::edit_id} signature]} {
        failed $signature
    } elseif {$signature ne $::draft::baseline} {
        failed "The live layout changed. Nothing was applied. Close this draft and load it again."
    } else { next 1 {} }
}

proc draft::applied {ok snapshot} {
    if {!$ok} { set ::draft::uncertain 1; failed $snapshot; return }
    set id $::draft::edit_id
    if {$id eq ""} {
        foreach container [dict get $snapshot container] {
            if {[dict get $container name] eq $::draft::name} {
                set id [dict get $container id]
                break
            }
        }
    }
    if {[catch {import $snapshot $id} error]} {
        set ::draft::uncertain 1
        failed "Commands completed, but read-back failed: $error"
    } else { set ::draft::message "Layout applied; draft undo history cleared. Further edits update this same container." }
}

# Copy only the pane structure. Applications stay in their original panes;
# commands for launching existing applications cannot be inferred safely.
proc draft::copy_layout {} {
    if {$::draft::busy || ![save_pane]} { return }
    set panes {}
    set columns {}
    set splits {}
    set id 0
    set previous 0
    set column_weight 1.0
    foreach column $::draft::columns {
        set rows {}
        set above 0
        set row_weight 1.0
        foreach row [dict get $column rows] {
            set old [dict get $row id]
            set pane [dict get $::draft::panes $old]
            dict unset pane summary
            dict set panes [incr id] $pane
            if {$above} {
                lappend splits [list $above down $id]
            } elseif {$previous} { lappend splits [list $previous right $id] }
            if {!$above} { set previous $id }
            set above $id
            if {$row ne [lindex [dict get $column rows] end]} {
                set row_weight [expr {$row_weight/2.0}]
            }
            lappend rows [dict create id $id weight $row_weight]
        }
        if {$column ne [lindex $::draft::columns end]} {
            set column_weight [expr {$column_weight/2.0}]
        }
        dict set column weight $column_weight
        dict set column rows $rows
        lappend columns $column
    }
    set ::draft::panes $panes
    set ::draft::columns $columns
    set ::draft::splits $splits
    set ::draft::selected 1
    set ::draft::nextid $id
    set ::draft::existing {}
    set ::draft::edit_id ""
    set ::draft::baseline {}
    set ::draft::history {}
    set ::draft::uncertain 0
    set ::draft::name work-copy
    .draft.header.name configure -state normal
    .draft.actions.create configure -text "Create in CoW"
    wm title .draft "CoW — draft container"
    .draft.actions.export configure -text "Export…"
    destroy .draft.actions.copy
    load_pane
    draw
    set ::draft::message "New draft: the pane structure is copied, not its running applications. Split sizes use CoW's defaults; choose a new name before creating."
}
