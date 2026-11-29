-- error: line 4: A condition can't be a vec (vec[num]): check its length instead (v.len > 0)
fun w(): num
    dec v := [1]
    say v, ret 1
    ret 0
