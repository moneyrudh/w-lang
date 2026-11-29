-- error: in lib/uses_missing.w on line 1: No module 'missing': there's no file lib/missing.w
use lib.uses_missing

fun w(): num
    ret 0
