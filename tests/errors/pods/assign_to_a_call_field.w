-- error: line 9: Only a variable, or a field or item of one, can be assigned
pod P
    a: num

fun make(): P
    ret P(a: 1)

fun w(): num
    make().a = 2
    ret 0
