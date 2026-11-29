-- error: line 4: 'pop' takes no values, got 1
fun w(): num
    dec v := [1]
    v.pop(1)
    ret 0
