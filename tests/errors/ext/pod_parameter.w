-- error: line 5: ext fun f: parameter 'p' is P, which C can't take (num, real, bool, str)
pod P
    a: num

ext fun f(p: P)

fun w(): num
    ret 0
