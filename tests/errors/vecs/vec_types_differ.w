-- error: line 4: Type mismatch in initialization: cannot assign vec[real] to vec[num]
fun w(): num
    dec a: vec[real] = [1.5]
    dec b: vec[num] = a
    ret 0
