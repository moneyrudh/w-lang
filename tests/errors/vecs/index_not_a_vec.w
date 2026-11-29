-- error: line 4: num can't be indexed: only a vec has items
fun w(): num
    dec n := 1
    log(n[0])
    ret 0
