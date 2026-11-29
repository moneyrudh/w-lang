-- error: line 4: 'v' is changed by pop, so it can't also be used elsewhere in the same statement
fun w(): num
    dec v := [1, 2]
    log(v.pop(), v.len)
    ret 0
