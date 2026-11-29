-- use: what a module defines, by its qualified name (D6)
use lib.shapes
use lib.deep.util
use lib.a
use lib.b

-- the main file's own names don't clash with a module's
dec made := 100

fun area(n: num): num
    ret n

fun bump(n: ref num)
    n = n + 1

fun w(): num
    dec c := shapes.make("ring", 2)
    dec d: shapes.Circle = shapes.Circle(name: "dot", r: 1)
    log("area 12 =>", shapes.area(c), "own area 5 =>", area(5))
    log("circle =>", c, d.name)
    log("module's global 1, main's 100 =>", shapes.made, made)
    dec cs: vec[shapes.Circle] = [c, shapes.make("big", 3)]
    log("made 2, util total 2 =>", shapes.made, util.total)
    util.add(10)
    bump(ref util.total)
    util.total = util.total + 1
    log("total 14 =>", util.total)
    log("names ab b a =>", a.both(), b.name(), b.other())
    log("a module's w is a function 7 =>", a.w())
    log("circles 2 3.000000 =>", cs.len, cs[1].r)
    ret 0
