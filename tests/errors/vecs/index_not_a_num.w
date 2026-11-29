-- error: line 4: A vec's index must be a num, got real
fun w(): num
    dec v := [1]
    log(v[1.5])
    ret 0
