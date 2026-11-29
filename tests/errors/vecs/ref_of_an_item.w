-- error: line 7: Argument 1 of 'bump': an item of a vec can't be passed with ref (pass the vec)
fun bump(n: ref num)
    n = n + 1

fun w(): num
    dec v := [1]
    bump(ref v[0])
    ret 0
