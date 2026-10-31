package require tcltest 2
namespace import ::tcltest::*
set root [file dirname [file dirname [file normalize [info script]]]]
foreach name {model draft edit} { source [file join $root tools cowcontainers-$name.tcl] }
# Keep model and command-generation tests independent of a display server.
proc winfo {args} { return 0 }
proc seed {} {
    set ::draft::panes [dict create 1 [dict create name one app {} command {} window {}] 2 [dict create name two app {} command {} window {}] 3 [dict create name three app {} command {} window {}]]
    set ::draft::tree [dict create axis vertical share 6000 first [dict create pane 1] second [dict create axis horizontal share 3000 first [dict create pane 2] second [dict create pane 3]]]
    set ::draft::name test; set ::draft::selected 1; set ::draft::nextid 3
    set ::draft::history {}; set ::draft::future {}; set ::draft::existing {}; set ::draft::edit_id {}
    set ::draft::saved [draft::state]
    draft::load_pane
}
test nested-1 {arbitrary nested layouts preserve proportions} -body {
    seed
    layout::validate $::draft::tree $::draft::panes
    set boxes [layout::boxes $::draft::tree 0 0 100 100]
    expr {[dict get $boxes 1] eq {0 0 100 60.0} && [lindex [dict get $boxes 2] 2] == 30}
} -result 1
test remove-1 {removing a pane promotes its sibling} -body {
    seed
    layout::leaves [layout::remove $::draft::tree 2]
} -result {1 3}
test undo-1 {pane renames and assignments undo and redo} -body {
    seed
    set ::draft::pane_name renamed
    draft::save_pane
    draft::undo
    set a [dict get $::draft::panes 1 name]
    draft::redo
    list $a [dict get $::draft::panes 1 name]
} -result {one renamed}
test swap-1 {swapping keeps the complete nested structure} -body {
    seed
    set ::draft::swap_target 3
    draft::swap
    list [layout::leaves $::draft::tree] [dict get $::draft::tree share]
} -result {{3 2 1} 6000}
test split-1 {split and removal have undo history} -body {
    seed
    draft::split left
    draft::remove
    draft::undo
    dict size $::draft::panes
} -result 4
test quote-1 {dollar references and quotes remain literal} -body {
    draft::quote {a $HOME "quoted" \ slash}
} -result {"a \$HOME \"quoted\" \\ slash"}
test json-1 {JSON strings escape all control characters} -body {
    layout::json_string "a\n\t\"\\"
} -result {"a\u000a\u0009\"\\"}
test commands-1 {apply sends a complete tree with a change token} -body {
    seed
    set ::draft::edit_id c1; set ::draft::original_name test; set ::draft::token abc
    set ::draft::existing [dict create 1 [dict create empty true]]
    set cmds [draft::commands 1]
    expr {[llength $cmds] == 1 && [string match {* -L * -j "abc"} [lindex $cmds 0]]}
} -result 1
test draft-1 {saved drafts are data, not executable Tcl} -body {
    seed
    set data [dict create version 1 state [draft::state] existing {} edit_id {} original_name {} token {}]
    dict set data state name {[error executed]}
    dict get [draft::decode $data] state name
} -result {[error executed]}
test draft-2 {reject repeated pane references} -body {
    seed
    dict set ::draft::tree second [dict create pane 1]
    catch {layout::validate $::draft::tree $::draft::panes}
} -result 1
test dirty-1 {unapplied entry text is considered unsaved} -body {
    seed
    set before [draft::dirty]
    set ::draft::command foo
    list $before [draft::dirty]
} -result {0 1}
test ancestor-1 {a nested pane can resize an outer split} -body {
    seed
    draft::select 3
    set ::draft::ancestor 1
    set ::draft::share 42
    draft::resize
    list [dict get $::draft::tree share] [dict get $::draft::tree second share]
} -result {4200 3000}
test literal-1 {script names cannot interpolate expressions or variables} -body {
    draft::literal {it's ${HOME} #{1}}
} -result {'it'"'"'s ${HOME} #{1}'}
set failures $::tcltest::numTests(Failed)
cleanupTests
if {$failures > 0} { exit 1 }
