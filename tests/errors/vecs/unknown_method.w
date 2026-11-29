-- error: line 4: A vec has no 'push' (it has add, add_front, pop, pop_front and len)
fun w(): num
    dec v := [1]
    v.push(2)
    ret 0
