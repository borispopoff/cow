#!/bin/sh
# A headless display keeps these checks separate from the user's desktop.
tclsh <<'TCL' || exit 77
if {[catch {package require json}]} { exit 1 }
TCL
exec "$1" -a "$2" "$3"
