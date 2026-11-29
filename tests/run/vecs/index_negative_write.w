-- exit: 1
-- writing outside the vec stops the program too (a negative index is always outside)
fun w(): num
    dec v := [1, 2]
    v[-1] = 5
    ret 0
