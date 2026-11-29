-- error: line 5: 'v' is changed by pop, so it can't also be used elsewhere in the same statement
fun w(): num
    dec v := [1, 2]
    dec u := [3, 4]
    u[v.pop()] = v[0]
    ret 0
