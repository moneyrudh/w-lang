-- error: line 7: Argument 1 of 'bump': a vec's len can't be passed with ref
fun bump(n: ref num)
    n = n + 1

fun w(): num
    dec v := [1]
    bump(ref v.len)
    ret 0
