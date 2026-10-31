# Pure layout operations. Trees use the same axes and shares as CoW snapshots.
namespace eval layout {}
proc layout::leaves {tree} {
    if {[dict exists $tree pane]} { return [list [dict get $tree pane]] }
    return [concat [leaves [dict get $tree first]] [leaves [dict get $tree second]]]
}
proc layout::replace {tree id replacement} {
    if {[dict exists $tree pane]} {
        if {[dict get $tree pane] eq $id} { return $replacement }
        return $tree
    }
    foreach side {first second} { dict set tree $side [replace [dict get $tree $side] $id $replacement] }
    return $tree
}
proc layout::remove {tree id} {
    if {[dict exists $tree pane]} {
        if {[dict get $tree pane] eq $id} { return {} }
        return $tree
    }
    set a [remove [dict get $tree first] $id]
    set b [remove [dict get $tree second] $id]
    if {$a eq {}} { return $b }
    if {$b eq {}} { return $a }
    dict set tree first $a
    dict set tree second $b
    return $tree
}
proc layout::boxes {tree x y w h} {
    if {[dict exists $tree pane]} { return [dict create [dict get $tree pane] [list $x $y $w $h]] }
    set fraction [expr {[dict get $tree share]/10000.0}]
    if {[dict get $tree axis] eq "horizontal"} {
        set first [boxes [dict get $tree first] $x $y [expr {$w*$fraction}] $h]
        set second [boxes [dict get $tree second] [expr {$x+$w*$fraction}] $y [expr {$w*(1-$fraction)}] $h]
    } else {
        set first [boxes [dict get $tree first] $x $y $w [expr {$h*$fraction}]]
        set second [boxes [dict get $tree second] $x [expr {$y+$h*$fraction}] $w [expr {$h*(1-$fraction)}]]
    }
    return [dict merge $first $second]
}
proc layout::check {tree panes {depth 0}} {
    if {$depth >= 64 || [dict size $panes] > 256 || ![dict size $panes]} { error "Layout is too large or empty." }
    if {[dict exists $tree pane]} {
        if {![dict exists $panes [dict get $tree pane]]} { error "Missing pane." }
        return
    }
    if {[dict get $tree axis] ni {horizontal vertical} ||
        ![string is integer -strict [dict get $tree share]] ||
        [dict get $tree share] < 1 || [dict get $tree share] > 9999} { error "Invalid split." }
    foreach side {first second} { check [dict get $tree $side] $panes [expr {$depth+1}] }
}
proc layout::validate {tree panes} {
    check $tree $panes
    set ids [leaves $tree]
    if {[lsort -unique $ids] ne [lsort $ids] || [lsort $ids] ne [lsort [dict keys $panes]]} { error "Repeated or unused pane." }
    set names {}
    dict for {id pane} $panes {
        if {![string is integer -strict $id] || $id < 1} { error "Invalid pane ID." }
        set name [dict get $pane name]
        if {$name eq {} || [string length $name] > 255 || $name in $names} { error "Pane names must be nonempty and unique." }
        lappend names $name
        foreach key {app command window} { dict get $pane $key }
    }
}
proc layout::json_string {s} {
    set result \"
    foreach c [split $s {}] {
        scan $c %c n
        if {$c eq "\"" || $c eq "\\"} { append result \\ $c
        } elseif {$n < 32} { append result [format {\u%04x} $n]
        } else { append result $c }
    }
    append result \"
    return $result
}
proc layout::json {tree panes existing} {
    if {[dict exists $tree pane]} {
        set id [dict get $tree pane]
        set fields [list "\"name\":[json_string [dict get $panes $id name]]"]
        if {[dict exists $existing $id]} { lappend fields "\"pane\":$id" }
        return "\{[join $fields ,]\}"
    }
    return [format { {"axis":"%s","share":%d,"first":%s,"second":%s} } \
        [dict get $tree axis] [dict get $tree share] \
        [json [dict get $tree first] $panes $existing] [json [dict get $tree second] $panes $existing]]
}
proc layout::path {tree id} {
    if {[dict exists $tree pane]} {
        if {[dict get $tree pane] eq $id} { return {} }
        error "Pane not found."
    }
    foreach side {first second} {
        set child [dict get $tree $side]
        if {$id in [leaves $child]} { return [linsert [path $child $id] 0 $side] }
    }
    error "Pane not found."
}
