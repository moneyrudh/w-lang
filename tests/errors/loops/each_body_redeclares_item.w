-- error: line 5: Variable already declared in this scope
fun w(): num
    dec v := [1]
    loop x in v
        dec x := "hi"
        log(x)
    ret 0
