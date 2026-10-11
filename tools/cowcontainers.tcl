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
    set timer ""
    if {$busy} { schedule; return }
    set busy 1
    request {show -a container} [list viewer::received container]
}

proc viewer::received {topic ok data} {
    variable busy
    variable pending
    variable message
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
            set message "Click a tab, pane or window entry to focus it. Hidden panes are listed below."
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
        $canvas bind $tag <Button-1> [list viewer::focus $id]
        incr index
    }
    return $height
}

proc viewer::draw {} {
    variable selected
    variable containers
    variable panes
    variable windows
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
            $canvas bind $row <Button-1> [list viewer::focus $active]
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

wm title . "CoW containers"
wm geometry . 900x600
wm minsize . 580 380
ttk::frame .toolbar -padding 8
ttk::label .toolbar.title -text "Container layouts"
ttk::button .toolbar.refresh -text Refresh -command viewer::schedule
pack .toolbar.title -side left
pack .toolbar.refresh -side right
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
    set viewer::selected [lindex [.body.list selection] 0]
    viewer::draw
}
bind .body.right.canvas <Configure> {viewer::draw}
bind .body.right.tabs <<TreeviewSelect>> {
    set item [lindex [.body.right.tabs selection] 0]
    if {[string match window:* $item]} { viewer::focus [string range $item 7 end] }
}
viewer::connect
