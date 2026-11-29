-- error: line 3: vec[num] + vec[num]: operators don't work on vecs (use their items)
fun w(): num
    dec v := [1] + [2]
    ret 0
