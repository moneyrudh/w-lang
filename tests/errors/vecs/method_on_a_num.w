-- error: line 4: num has no 'add': only a vec has add, add_front, pop and pop_front
fun w(): num
    dec n := 1
    n.add(1)
    ret 0
