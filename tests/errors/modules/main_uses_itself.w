-- error: line 2: 'main_uses_itself' is the program's main file: it can't be used as a module
use main_uses_itself

fun w(): num
    ret 0
