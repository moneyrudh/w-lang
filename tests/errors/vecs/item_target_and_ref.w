-- error: line 8: 'v' is passed with ref, so it can't also be used elsewhere in the same statement
fun grow(v: ref vec[num]): num
    v.add(1)
    ret 1

fun w(): num
    dec v := [1, 2]
    v[0] = grow(ref v)
    ret 0
