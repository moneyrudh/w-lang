-- error: in lib/other.w on line 1: ext fun abs is declared elsewhere with other types: C has one abs
use lib.other

ext fun abs(n: num): num

fun w(): num
    ret 0
