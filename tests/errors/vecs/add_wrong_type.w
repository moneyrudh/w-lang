-- error: line 4: 'add' on a vec[num]: cannot add str
fun w(): num
    dec v := [1]
    v.add("x")
    ret 0
