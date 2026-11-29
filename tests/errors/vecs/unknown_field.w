-- error: line 4: A vec has no field 'size' (it has len)
fun w(): num
    dec v := [1]
    log(v.size)
    ret 0
