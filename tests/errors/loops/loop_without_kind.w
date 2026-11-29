-- error: line 4: Expected 'while', 'until', 'forever' or a name (loop x in v) after 'loop'
fun w(): num
    dec x: num = 1
    loop x < 5
        x = x + 1
    ret x
