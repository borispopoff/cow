package require tcltest 2
namespace import ::tcltest::*
set root [file dirname [file dirname [file normalize [info script]]]]
source [file join $root tools cowcontainers-io.tcl]
# A small parser stand-in keeps transport tests runnable without Tcllib.
namespace eval json {}
proc json::json2dict {s} { if {$s eq "ok"} { return {ok true data done} }; error "bad JSON" }
proc answer {ok data} { set ::answer [list $ok $data] }
proc child {body} {
    set f [file tempfile path]
    puts $f $body; close $f
    return $path
}
test fragmented-1 {collect separate reads before decoding} -body {
    set p [child {puts -nonewline o; flush stdout; after 10; puts -nonewline k}]
    transport::request [list [info nameofexecutable] $p] answer
    vwait ::answer
    file delete $p
    list $::answer [dict size $::transport::jobs]
} -result {{1 done} 0}
test timeout-1 {stalled reads complete and clear their timer} -body {
    set ::transport::timeout 20
    set p [child {after 100}]
    transport::request [list [info nameofexecutable] $p] answer
    vwait ::answer
    file delete $p
    list [lindex $::answer 0] [string match {*timed out*} [lindex $::answer 1]] [dict size $::transport::jobs]
} -result {0 1 0}
test limit-1 {oversized responses fail} -body {
    set ::transport::timeout 1000; set ::transport::limit 10
    set p [child {puts [string repeat x 30]}]
    transport::request [list [info nameofexecutable] $p] answer
    vwait ::answer
    file delete $p
    list [lindex $::answer 0] [string match {*size limit*} [lindex $::answer 1]]
} -result {0 1}
test malformed-1 {bad responses fail once} -body {
    set p [child {puts invalid}]
    transport::request [list [info nameofexecutable] $p] answer
    vwait ::answer
    file delete $p
    set ::answer
} -result {0 {bad JSON}}
test cancel-1 {cancellation releases pending requests once} -body {
    set ::transport::limit 1000
    set p [child {after 100}]
    transport::request [list [info nameofexecutable] $p] answer
    transport::cancel_all
    file delete $p
    list [dict size $::transport::jobs] [lindex $::answer 0] [string match {Cancelled*} [lindex $::answer 1]]
} -result {0 0 1}
set failures $::tcltest::numTests(Failed)
cleanupTests
if {$failures} { exit 1 }
