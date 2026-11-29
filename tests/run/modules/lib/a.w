-- a and b use each other
use b

fun name(): str
    ret "a"

fun both(): str
    ret name() + b.name()

-- only the main file's w() is the program's start; here it's an ordinary function
fun w(): num
    ret 7
