#!/usr/bin/env wish
#
# Tk script to create/edit/display containers in CoW.
#
# Copyright (c) Thomas Adam <thomas@xteddy.org>

package require Tk 8.6
if {[catch {package require json} message]} {
    puts stderr "cowcontainers: install Tcllib (json): $message"
    exit 1
}

namespace eval viewer {
    variable selected ""
    variable containers {}
    variable panes {}
    variable windows {}
    variable pending {}
    variable busy 0
    variable timer ""
    variable stream ""
    variable previous ""
    variable selected_window ""
    variable regions {}
    variable drag {}
    variable drop {}
    variable message "Connecting to CoW…"
}

# Commands use Tcl argument lists, never a shell or eval of server data.
# Read asynchronously so an unavailable WM cannot block Tk's event loop.
proc viewer::request {command callback} {
    variable replies
    if {[catch {open [list | moocow {*}$command 2>@stderr] r} channel]} {
        {*}$callback 0 $channel
        return
    }
    set replies($channel) ""
    fconfigure $channel -blocking 0 -encoding utf-8
    fileevent $channel readable [list viewer::response $channel $callback]
}

proc viewer::response {channel callback} {
    variable replies
    if {[catch {read $channel} bytes]} {
        set result $bytes
        set ok 0
    } else {
        append replies($channel) $bytes
        if {![eof $channel]} { return }
        set ok 0
        if {[catch {
            set reply [json::json2dict $replies($channel)]
            set ok [expr {[dict get $reply ok] eq "true"}]
            if {$ok} {
                set result ""
                if {[dict exists $reply data]} { set result [dict get $reply data] }
            } else {
                set result [dict get $reply error]
            }
        } error]} {
            set result "Invalid CoW response: $error"
            set ok 0
        }
    }
    fileevent $channel readable {}
    catch {close $channel}
    unset replies($channel)
    {*}$callback $ok $result
}

proc viewer::schedule {} {
    variable timer
    if {$timer eq ""} { set timer [after 200 viewer::refresh] }
}

proc viewer::refresh {} {
    variable timer
    variable busy
    variable drag
    set timer ""
    if {$busy || $drag ne ""} { schedule; return }
    set busy 1
    request {show -a container} [list viewer::received container]
}

proc viewer::received {topic ok data} {
    variable busy
    variable pending
    variable message
    variable drag
    if {$topic eq "window" && $drag ne ""} {
        after 100 [list viewer::received $topic $ok $data]
        return
    }
    if {!$ok} {
        set busy 0
        set message $data
        return
    }
    dict set pending $topic $data
    switch $topic {
        container { request {show -a pane} [list viewer::received pane] }
        pane { request {show -a window} [list viewer::received window] }
        window {
            variable containers
            variable panes
            variable windows
            variable selected
            set containers [dict get $pending container]
            set panes [dict get $pending pane]
            set windows [dict get $pending window]
            set busy 0
            .body.list delete [.body.list children {}]
            foreach container $containers {
                set id [dict get $container id]
                set name [dict get $container name]
                if {$name eq ""} { set name $id }
                .body.list insert {} end -id $id -text $name -values \
                    [list [dict get $container output] [dict get $container desk]]
            }
            if {$selected eq "" || ![.body.list exists $selected]} {
                set selected [lindex [.body.list children {}] 0]
            }
            if {$selected ne ""} { .body.list selection set $selected }
            set message "Drag pane bodies: edge = split, centre = merge tabs. Escape cancels. Selection stays here."
            draw
        }
    }
}

proc viewer::focus {id} {
    request [list focus -f -i $id] viewer::focused
}

proc viewer::focused {ok data} {
    variable message
    if {!$ok} { set message $data } else { schedule }
}

proc viewer::select_window {id} {
    variable selected_window
    set selected_window $id
    if {[.body.right.tabs exists "window:$id"] &&
        [.body.right.tabs selection] ne [list "window:$id"]} {
        .body.right.tabs selection set "window:$id"
    }
    .toolbar.focus configure -state [expr {$id eq "" ? "disabled" : "normal"}]
}

proc viewer::drag_start {pane id empty x y} {
    variable drag
    select_window $id
    set drag [list $pane $id $x $y $empty]
}

proc viewer::drag_motion {x y} {
    variable drag
    variable drop
    variable regions
    variable message
    set c .body.right.canvas
    $c delete drop-preview
    set drop {}
    if {$drag eq ""} { return }
    lassign $drag source id startx starty empty
    if {abs($x-$startx)+abs($y-$starty) < 6} { return }
    dict for {pane region} $regions {
        lassign $region left top width height target
        if {$pane == $source || $target eq "" || $target eq "null" ||
            $x < $left || $x >= $left+$width || $y < $top || $y >= $top+$height} { continue }
        set right [expr {$left+$width}]
        set bottom [expr {$top+$height}]
        set nx [expr {($x-$left)/double($width)}]
        set ny [expr {($y-$top)/double($height)}]
        set nearest [expr {min($nx,1-$nx,$ny,1-$ny)}]
        set edge ""
        if {$nearest < 0.25} {
            if {$nearest == $nx} {
                set edge left
                set right [expr {$left+$width/2}]
            } elseif {$nearest == 1-$nx} {
                set edge right
                set left [expr {$left+$width/2}]
            } elseif {$nearest == $ny} {
                set edge up
                set bottom [expr {$top+$height/2}]
            } else {
                set edge down
                set top [expr {$top+$height/2}]
            }
        }
        if {$empty && $edge eq ""} {
            set message "Move an empty pane to an edge; it has no tabs to merge."
            return
        }
        set drop [list $target $edge]
        set message [expr {$edge eq "" ? "Release to merge this pane's tabs into the target." :
            "Release to move this pane $edge of the target (left/right moves beside its column)."}]
        $c create rectangle $left $top $right $bottom -outline #2879bd \
            -width 3 -dash {5 3} -tags drop-preview
        break
    }
}

proc viewer::drag_end {x y} {
    variable drag
    variable drop
    if {$drag eq ""} { return }
    drag_motion $x $y
    set source [lindex $drag 1]
    set destination $drop
    cancel_drag
    if {$destination eq ""} { return }
    lassign $destination target edge
    # Identifiers come from CoW, not titles/names; quote # selectors so
    # older moocow argument joining cannot turn them into comments.
    set command "window-container -m -t '#$target' -s '#$source'"
    if {$edge ne ""} { append command " -e $edge" }
    request [list $command] viewer::focused
}

proc viewer::cancel_drag {} {
    variable drag
    variable drop
    set drag {}
    set drop {}
    .body.right.canvas delete drop-preview
}

proc viewer::window_title {window} {
    foreach field {title app_id id} {
        set label [dict get $window $field]
        if {[string trim $label] ne ""} { return $label }
    }
}

proc viewer::tab_label {label width} {
    set label [string map {\n " " \r " " \t " "} $label]
    if {[font measure TkDefaultFont $label] <= $width} { return $label }
    if {[font measure TkDefaultFont …] > $width} { return "" }
    while {[font measure TkDefaultFont "$label…"] > $width} {
        set label [string range $label 0 end-1]
    }
    return "$label…"
}

proc viewer::tab_strip {canvas members active x y width height} {
    set count [llength $members]
    if {$count < 2} { return 0 }
    set height [expr {min($height, [font metrics TkDefaultFont -linespace]+10)}]
    set step [expr {$width/$count}]
    set index 0
    foreach window $members {
        set id [dict get $window id]
        set left [expr {$x+$index*$step}]
        set right [expr {$left+$step}]
        set chosen [expr {$id eq $active}]
        set bg [expr {$chosen ? "#365f78" : "#d8d8d8"}]
        set fg [expr {$chosen ? "#ffffff" : "#202020"}]
        # Separate tags prevent a tab click also activating the pane body.
        set tag "tab:$id"
        $canvas create rectangle $left $y $right [expr {$y+$height}] \
            -fill $bg -outline #555555 -tags $tag
        if {$height >= [font metrics TkDefaultFont -linespace]} {
            $canvas create text [expr {($left+$right)/2}] [expr {$y+$height/2}] \
                -text [tab_label [window_title $window] [expr {$step-10}]] \
                -font TkDefaultFont -fill $fg -tags $tag
        }
        $canvas bind $tag <Button-1> [list viewer::select_window $id]
        incr index
    }
    return $height
}

proc viewer::draw {} {
    variable selected
    variable containers
    variable panes
    variable windows
    variable regions
    variable drag
    if {$drag ne ""} { return }
    set regions {}
    set canvas .body.right.canvas
    $canvas delete all
    .body.right.tabs delete [.body.right.tabs children {}]
    if {$selected eq ""} {
        $canvas create text 24 24 -anchor nw -text "No containers in this session."
        return
    }
    foreach container $containers {
        if {[dict get $container id] eq $selected} { break }
    }
    set frame [dict get $container frame]
    set scale [expr {min((max(100,[winfo width $canvas])-40.0)/max(1,[dict get $frame width]),
        (max(100,[winfo height $canvas])-40.0)/max(1,[dict get $frame height]))}]
    $canvas create rectangle 20 20 \
        [expr {20+[dict get $frame width]*$scale}] \
        [expr {20+[dict get $frame height]*$scale}] -fill #d8d8d8 -outline #555555
    foreach pane $panes {
        if {[dict get $pane container_id] ne $selected} { continue }
        set id [dict get $pane id]
        set title [dict get $pane name]
        if {$title eq ""} { set title "Pane $id" }
        set active [dict get $pane active_window_id]
        set box [dict get $pane frame]
        set focused 0
        set row "pane$id"
        set state ""
        set members {}
        set empty [expr {[dict get $pane empty] eq "true"}]
        if {[dict get $pane tab_count] > 1} {
            lappend state "[dict get $pane tab_count] tabs"
        }
        foreach flag {empty hidden collapsed} {
            if {[dict get $pane $flag] eq "true"} { lappend state $flag }
        }
        .body.right.tabs insert {} end -id $row -text $title -open true -values [list [join $state {, }]]
        foreach window $windows {
            if {[dict get $window container_id] ne $selected || [dict get $window pane_id] != $id} { continue }
            set wid [dict get $window id]
            if {$wid eq $active} {
                if {!$empty} { append title "\n" [window_title $window] }
                set focused [expr {[dict get $window focused] eq "true"}]
                # Occupied panes use the actual window frame, not the
                # layout's allocation (which can be stale after hiding a
                # sibling, and excludes shared decoration edges).
                foreach field {x y width height} {
                    dict set box $field [dict get $window frame_$field]
                }
            }
            # Vacant panes have a CoW placeholder surface, not an app tab.
            if {$empty} { continue }
            lappend members $window
            set tabstate [expr {$wid eq $active ? "active" : ""}]
            .body.right.tabs insert $row end -id "window:$wid" \
                -text [window_title $window] -values [list $tabstate]
        }
        if {[dict get $pane hidden] eq "true"} { continue }
        set x [expr {20+([dict get $box x]-[dict get $frame x])*$scale}]
        set y [expr {20+([dict get $box y]-[dict get $frame y])*$scale}]
        set width [expr {[dict get $box width]*$scale}]
        set height [expr {[dict get $box height]*$scale}]
        if {$width <= 0 || $height <= 0} { continue }
        dict set regions $id [list $x $y $width $height $active]
        set colour [expr {$focused ? "#8ac9c2" : "#eeeeee"}]
        $canvas create rectangle $x $y [expr {$x+$width}] [expr {$y+$height}] \
            -fill $colour -outline #555555 -tags $row
        set strip [tab_strip $canvas $members $active $x $y $width $height]
        if {$empty} { append title "\n(empty)" }
        if {$width > 45 && $height-$strip > 35} {
            $canvas create text [expr {$x+$width/2}] [expr {$y+$strip+($height-$strip)/2}] \
                -text $title -width [expr {$width-12}] -tags $row
        }
        if {$active ne "" && $active ne "null"} {
            $canvas bind $row <Button-1> [list viewer::drag_start $id $active $empty %x %y]
        }
    }
}

proc viewer::connect {} {
    variable stream
    variable message
    if {[catch {open {|cowbar 2>@stderr} r} stream]} {
        set message $stream
        after 2000 viewer::connect
        return
    }
    fconfigure $stream -blocking 0 -encoding utf-8
    fileevent $stream readable viewer::status
    schedule
}

proc viewer::status {} {
    variable stream
    variable previous
    variable message
    # Bound work per callback so a busy compositor cannot starve Tk.
    for {set i 0} {$i < 16} {incr i} {
        if {[gets $stream line] < 0} { break }
        if {$line ne $previous} { set previous $line; schedule }
    }
    if {[eof $stream]} {
        fileevent $stream readable {}
        catch {close $stream}
        set message "Disconnected; reconnecting…"
        set previous ""
        after 2000 viewer::connect
    }
}

source [file join [file dirname [info script]] cowcontainers-draft.tcl]
source [file join [file dirname [info script]] cowcontainers-edit.tcl]

wm title . "CoW containers"
wm geometry . 900x600
wm minsize . 580 380
ttk::frame .toolbar -padding 8
ttk::label .toolbar.title -text "Container layouts"
ttk::button .toolbar.new -text "New layout…" -command draft::open
ttk::button .toolbar.edit -text "Edit layout…" -command draft::edit
ttk::button .toolbar.refresh -text Refresh -command viewer::schedule
ttk::button .toolbar.focus -text "Focus selected" -state disabled \
    -command {if {$viewer::selected_window ne ""} {viewer::focus $viewer::selected_window}}
pack .toolbar.title -side left
pack .toolbar.new -side left -padx 8
pack .toolbar.edit -side left
pack .toolbar.refresh -side right
pack .toolbar.focus -side right -padx 8
pack .toolbar -fill x
ttk::panedwindow .body -orient horizontal
ttk::treeview .body.list -columns {output desk} -show {tree headings} -selectmode browse
.body.list heading #0 -text Container
.body.list heading output -text Output
.body.list heading desk -text Desk
.body.list column #0 -width 125
.body.list column output -width 100
.body.list column desk -width 45
ttk::panedwindow .body.right -orient vertical
canvas .body.right.canvas -background #fafafa -highlightthickness 0
ttk::treeview .body.right.tabs -columns state -show {tree headings} -selectmode browse
.body.right.tabs heading #0 -text "Panes / windows"
.body.right.tabs heading state -text State
.body.right add .body.right.canvas -weight 3
.body.right add .body.right.tabs -weight 1
.body add .body.list -weight 0
.body add .body.right -weight 1
pack .body -fill both -expand true
ttk::label .status -textvariable viewer::message -padding 8 -wraplength 850
pack .status -fill x
bind .body.list <<TreeviewSelect>> {
    set choice [lindex [.body.list selection] 0]
    if {$choice ne $viewer::selected} {
        viewer::cancel_drag
        viewer::select_window ""
        set viewer::selected $choice
    }
    viewer::draw
}
bind .body.right.canvas <Configure> {viewer::draw}
bind .body.right.canvas <B1-Motion> {viewer::drag_motion %x %y}
bind .body.right.canvas <ButtonRelease-1> {viewer::drag_end %x %y}
bind . <Escape> {viewer::cancel_drag; viewer::draw}
bind .body.right.tabs <<TreeviewSelect>> {
    set item [lindex [.body.right.tabs selection] 0]
    if {[string match window:* $item]} { viewer::select_window [string range $item 7 end] }
}
viewer::connect
