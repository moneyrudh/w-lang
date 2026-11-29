-- a module: its own names unqualified, the modules it uses qualified
use deep.util

pod Circle
    name: str
    r: real

dec made := 0

fun make(name: str, r: real): Circle
    made = made + 1
    util.add(1)
    ret Circle(name: name, r: r)

fun area(c: Circle): real
    ret 3 * c.r * util.twice(c.r) / 2
