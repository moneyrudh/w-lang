-- error: line 4: Expected the item's name after the index: loop i, x in v
fun w(): num
    dec v := [1]
    loop i, in v, log(i)
    ret 0
