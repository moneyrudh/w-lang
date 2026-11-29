-- error: line 6: 'add' changes the vec, so it needs a variable (or a field or item of one)
fun make(): vec[num]
    ret [1]

fun w(): num
    make().add(1)
    ret 0
