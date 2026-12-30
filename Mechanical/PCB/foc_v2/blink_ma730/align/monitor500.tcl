# Source from the existing center500 OpenOCD session. No target writes.
# Call monitor_start before the run, monitor_poll after each heartbeat and
# once more after stopping, before reset. Failure must not stall heartbeat.
set monitor_file build/center500.live
proc monitor_start {{target 500}} {
    global monitor_file monitor_next
    set monitor_next 0
    set f [open $monitor_file w]
    puts $f "CENTER500 [clock milliseconds] $target"
    close $f
}
proc monitor_poll {} {
    global monitor_file monitor_next
    set count [lindex [read_memory 0x20010140 32 1] 0]
    if {$count > 2012 || $count < $monitor_next} {return}
    set words [expr {4*($count-$monitor_next)}]
    if {$words > 16} {set words 16}
    if {$words} {
        set data [read_memory [expr {0x20010164+16*$monitor_next}] 32 $words]
    }
    set report [read_memory 0x2001821c 32 11]
    set f [open $monitor_file a]
    if {$words} {
        puts $f "DATA $monitor_next $data"
        incr monitor_next [expr {$words/4}]
    }
    puts $f "STATE $report"
    close $f
}
