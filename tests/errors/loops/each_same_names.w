-- error: line 4: The loop's index and item need different names ('x')
fun w(): num
    dec v := [1]
    loop x, x in v, log(x)
    ret 0
