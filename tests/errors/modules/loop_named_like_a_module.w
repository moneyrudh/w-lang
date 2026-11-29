-- error: line 5: 'util' is the name of a module this file uses: pick another name
use lib.util

fun w(): num
    loop util in [1], log(util)
    ret 0
