-- error: line 11: 'p.v' is passed with ref, so it can't also be used elsewhere in the same statement
pod P
    v: vec[num]

fun grow(v: ref vec[num]): num
    v.add(1)
    ret 1

fun w(): num
    dec p: P
    p.v[0] = grow(ref p.v)
    ret 0
