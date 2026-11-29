-- error: line 3: The items of a vec must have one type: item 1 is num, item 2 is str
fun w(): num
    dec v := [1, "a"]
    ret 0
