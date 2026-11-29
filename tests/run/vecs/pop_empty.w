-- exit: 1
-- pop from an empty vec stops the program
fun w(): num
    dec v := [7]
    log("pop 7 =>", v.pop())
    log(v.pop())
    ret 0
