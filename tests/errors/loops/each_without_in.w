-- error: line 4: Expected 'while', 'until', 'forever' or a name (loop x in v) after 'loop'
fun w(): num
    dec v := [1]
    loop x v, log(x)
    ret 0
