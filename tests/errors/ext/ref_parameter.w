-- error: line 2: ext fun f: parameter 'n' can't be a ref (C gets values: num, real, bool, str)
ext fun f(n: ref num)

fun w(): num
    ret 0
