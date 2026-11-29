-- error: line 3: Type too deeply nested (more than 32 vecs inside each other)
fun w(): num
    dec v: vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[vec[num]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]]
    ret 0
