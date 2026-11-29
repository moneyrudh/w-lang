-- error: line 3: An empty [] has no item type: give it one where it goes (dec v: vec[num] = [])
fun w(): num
    dec v := [[], []]
    ret 0
