-- loop x in v / loop i, x in v (D5): over a copy of v taken when the loop starts; x is a copy
-- of each item
pod Ball
    name: str
    hp: num

dec names: vec[str] = ["ann", "bo"]

fun total(v: vec[num]): num
    dec sum := 0
    loop x in v, sum = sum + x
    ret sum

fun first_over(v: vec[num], limit: num): num
    loop i, x in v
        say x > limit, ret i
    ret -1

fun find(v: vec[str], start: str): str
    loop s in v
        dec copy := s
        say copy is start + "o", ret copy
    ret "none"

fun w(): num
    dec v := [3, 1, 4, 1, 5]
    log("total 14 =>", total(v))
    log("first over 3 is at 2 =>", first_over(v, 3))
    log("none over 9 -1 =>", first_over(v, 9))

    -- skip and stop
    dec odd := 0
    loop x in v
        say x % 2 is 0, skip
        say x is 5, stop
        odd = odd + 1
    log("odd before 5: 3 =>", odd)

    -- changing v inside the loop doesn't change what the loop goes over
    dec count := 0
    loop x in v
        v.add(x)
        count = count + 1
    log("went over 5, v now 10 =>", count, v.len)

    -- x is a copy; change an item through its index
    dec balls := [Ball(name: "a", hp: 1), Ball(name: "b", hp: 2)]
    loop b in balls
        b.hp = 100
        b.name = b.name + "!"
    log("balls unchanged =>", balls)
    loop i, b in balls
        balls[i].hp = b.hp * 10
    log("through the index 10 20 =>", balls[0].hp, balls[1].hp)

    -- strs, a global, nested loops, an empty vec
    dec joined := ""
    loop n in names, joined = joined + n + ";"
    log("joined ann;bo; =>", joined)
    dec grid := [[1, 2], [3]]
    dec cells := 0
    loop row in grid
        loop cell in row, cells = cells + cell
    log("cells 6 =>", cells)
    dec empty: vec[num]
    loop x in empty, log("never")
    log("empty: no items =>", "ok")

    -- the loop's names hide outer ones until the loop ends
    dec x := "outer"
    loop x in ["inner"], log("inner =>", x)
    log("outer again =>", x)

    -- ret from inside a loop over strs
    log("found bo =>", find(names, "b"))
    ret 0
