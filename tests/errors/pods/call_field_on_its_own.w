-- error: line 9: Expected a call: a value on its own does nothing
pod P
    a: num

fun make(): P
    ret P(a: 1)

fun w(): num
    make().a
    ret 0
