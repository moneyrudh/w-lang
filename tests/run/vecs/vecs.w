-- vecs: values, items, len, add / pop at both ends, copy-on-write (D4, D14, D15)
pod Ball
    name: str
    hp: num

pod Team
    name: str
    players: vec[Ball]

dec scores: vec[num] = [10, 20]

fun total(v: vec[num]): num
    dec sum := 0
    dec i := 0
    loop while i < v.len
        sum = sum + v[i]
        i = i + 1
    ret sum

-- changing a copy (a parameter) never changes the caller's vec
fun change_copy(v: vec[num]): vec[num]
    v[0] = 99
    v.add(5)
    ret v

fun fill(v: ref vec[num], n: num)
    dec i := 0
    loop while i < n
        v.add(i)
        i = i + 1

fun names_of(team: Team): vec[str]
    dec names: vec[str] = []
    dec i := 0
    loop while i < team.players.len
        names.add(team.players[i].name)
        i = i + 1
    ret names

fun add_score(n: num)
    scores.add(n)

fun w(): num
    -- values and items
    dec v := [1, 2, 3]
    log("v [1, 2, 3] 3 =>", v, v.len)
    log("v[0] v[2] 1 3 =>", v[0], v[2])
    v[1] = 20
    log("v[1] = 20 [1, 20, 3] =>", v)
    dec reals: vec[real] = [1, 2.5]
    log("reals [1.000000, 2.500000] =>", reals)
    dec mixed := [1, 2.5]
    log("mixed [1.000000, 2.500000] =>", mixed)
    dec flags := [true, false]
    log("flags [true, false] =>", flags)
    dec letters := ['a', 'b']
    log("letters [a, b] =>", letters)
    dec empty: vec[num]
    log("empty [] 0 =>", empty, empty.len)
    empty = []
    log("empty again [] =>", empty)

    -- both ends
    dec q: vec[num] = []
    q.add(2)
    q.add(3)
    q.add_front(1)
    q.add_front(0)
    log("q [0, 1, 2, 3] =>", q)
    dec back := q.pop()
    dec front := q.pop_front()
    log("popped 3 0 [1, 2] =>", back, front, q)

    -- copy-on-write
    dec a := [1, 2, 3]
    dec b := a
    b[0] = 100
    b.add(4)
    log("a unchanged [1, 2, 3] =>", a, "b [100, 2, 3, 4] =>", b)
    dec c := change_copy(a)
    log("a still [1, 2, 3] =>", a, "c [99, 2, 3, 5] =>", c)
    log("total 6 =>", total(a))

    -- ref: the caller's vec
    dec filled: vec[num] = []
    fill(ref filled, 4)
    log("filled [0, 1, 2, 3] =>", filled)

    -- many items: growing, and a ring that wraps around
    dec big: vec[num] = []
    fill(ref big, 1000)
    dec i := 0
    loop while i < 500
        dec x := big.pop_front()
        big.add(x)
        i = i + 1
    log("big 1000 500 499 =>", big.len, big[0], big[999])

    -- strs and pods as items
    dec words := ["a", "b"]
    dec more := words
    more[0] = more[0] + "!"
    words.add("c" + "d")
    log("words [a, b, cd] more [a!, b] =>", words, more)
    dec team := Team(name: "reds", players: [Ball(name: "ann", hp: 3), Ball(name: "bo", hp: 5)])
    team.players[1].hp = team.players[1].hp + 1
    team.players.add(Ball(name: "cy"))
    log("team =>", team)
    log("names [ann, bo, cy] =>", names_of(team))
    dec copy := team
    copy.players[0].name = "zed"
    log("copy zed, team ann =>", copy.players[0].name, team.players[0].name)

    -- vecs of vecs
    dec grid := [[1, 2], [3]]
    grid[1].add(4)
    grid.add([])
    log("grid [[1, 2], [3, 4], []] 4 =>", grid, grid[1][1])
    log("empty items take the others' type [[], [1]] =>", [[], [1]])

    -- a global
    add_score(30)
    log("scores [10, 20, 30] 60 =>", scores, total(scores))
    ret 0
