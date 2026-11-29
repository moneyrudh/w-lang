-- error: line 5: 'ref' isn't allowed in a method call
fun w(): num
    dec v := [1]
    dec n := 2
    v.add(ref n)
    ret 0
