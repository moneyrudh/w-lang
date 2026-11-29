-- error: line 3: Item 2 of the vec: cannot use str as num
fun w(): num
    dec v: vec[num] = [1, "a"]
    ret 0
