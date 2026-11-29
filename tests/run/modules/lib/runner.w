-- a module's w() is an ordinary function there: it can call it too
fun w(): num
    ret 40

fun answer(): num
    ret w() + 2

fun share(total: num, parts: num): num
    ret total / parts
