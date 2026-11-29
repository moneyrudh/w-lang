-- v[i] = value works out the value before it finds the item: the value may grow the vec (and
-- move its items)
dec gs: vec[str] = ["a", "b"]
dec gn: vec[num] = [1, 2]

fun grows(): str
    gs.add("e")
    gs.add("f")
    gs.add("g")
    ret "new"

fun grows_num(): num
    dec i := 0
    loop while i < 10
        gn.add(i)
        i = i + 1
    ret 7

pod Box
    items: vec[num]

dec gb := Box(items: [1])

fun grows_box(): num
    dec i := 0
    loop while i < 10
        gb.items.add(i)
        i = i + 1
    ret 5

dec gv: vec[vec[num]] = [[1]]

fun grows_outer(): num
    gv.add([])
    gv.add([])
    gv.add([])
    gv.add([])
    ret 9

fun w(): num
    gs[0] = grows()
    log("str item new, 5 items =>", gs[0], gs.len)
    gn[1] = grows_num()
    log("num item 7, 12 items =>", gn[1], gn.len)
    gb.items[0] = grows_box()
    log("field item 5 =>", gb.items[0])
    gv[0].add(grows_outer())
    log("item of an item [1, 9] =>", gv[0])
    ret 0
