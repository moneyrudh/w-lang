-- error: line 4: 'v' is changed by add, so it can't also be used elsewhere in the same statement
fun w(): num
    dec v := [1, 2]
    v.add(v[0])
    ret 0
