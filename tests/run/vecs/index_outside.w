-- exit: 1
-- an index outside the vec stops the program with a trace
fun third(v: vec[num]): num
    ret v[2]

fun w(): num
    dec v := [1, 2]
    log("third of [1, 2, 3] 3 =>", third([1, 2, 3]))
    log(third(v))
    ret 0
