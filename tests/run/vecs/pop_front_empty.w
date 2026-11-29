-- exit: 1
-- pop_front from an empty vec stops the program (an empty vec without any value too)
fun w(): num
    dec v: vec[str]
    log(v.pop_front())
    ret 0
