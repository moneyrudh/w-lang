-- error: line 5: 'util' is the name of a module this file uses: pick another name
use lib.util

fun w(): num
    dec util := 1
    ret util
