-- used by the main file and by lib/shapes.w: loaded once
dec total := 0

fun add(n: num)
    total = total + n

fun twice(x: real): real
    ret x * 2
