-- error: line 4: A vec's len can't be assigned: it changes with add and pop
fun w(): num
    dec v := [1]
    v.len = 3
    ret 0
