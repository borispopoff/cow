# All subprocess reads have a deadline and a byte limit. No shell evaluates
# arguments, and completion always releases the channel and timer first.
namespace eval transport {
    variable jobs {}
    variable timeout 10000
    variable limit 4194304
}
proc transport::request {argv callback {envelope 1}} {
    variable jobs
    if {[catch {open [list | {*}$argv 2>@stderr] r} ch]} { {*}$callback 0 $ch; return }
    fconfigure $ch -blocking 0 -translation binary -encoding binary
    dict set jobs $ch [dict create callback $callback envelope $envelope data {} \
        timer [after $::transport::timeout [list transport::finish $ch 0 "Request timed out; its command may already have run."]]]
    fileevent $ch readable [list transport::readable $ch]
}
proc transport::finish {ch ok data} {
    variable jobs
    if {![dict exists $jobs $ch]} { return }
    set job [dict get $jobs $ch]
    dict unset jobs $ch
    after cancel [dict get $job timer]
    fileevent $ch readable {}
    catch {close $ch}
    {*}[dict get $job callback] $ok $data
}
proc transport::readable {ch} {
    variable jobs
    if {[catch {read $ch 65536} bytes]} { finish $ch 0 $bytes; return }
    set data [dict get $jobs $ch data]
    append data $bytes
    if {[string length $data] > $::transport::limit} { finish $ch 0 "Response exceeded the size limit."; return }
    dict set jobs $ch data $data
    if {![eof $ch]} { return }
    if {[catch {
        set data [json::json2dict [encoding convertfrom utf-8 $data]]
        if {[dict get $jobs $ch envelope]} {
            if {[dict get $data ok] ni {true 1}} { error [dict get $data error] }
            set data [expr {[dict exists $data data] ? [dict get $data data] : {}}]
        }
    } error]} { finish $ch 0 $error; return }
    finish $ch 1 $data
}
proc transport::cancel_all {} {
    foreach ch [dict keys $::transport::jobs] { finish $ch 0 "Cancelled; a submitted command may already have run." }
}
