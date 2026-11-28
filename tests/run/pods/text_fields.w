-- pods with str fields: every pod variable owns its own copy of its text (D2, D13)
pod Tag
    label: str
    level: num

pod Player
    name: str
    tag: Tag
    score: num

dec champion := Player(name: "ada", tag: Tag(label: "gold"))

fun make(name: str): Player
    dec p := Player(name: name + "!", score: 1)
    ret p

fun rename(p: Player): Player
    p.name = "renamed"
    ret p

fun promote(p: ref Player)
    p.tag.label = p.tag.label + "+"
    p.tag.level = p.tag.level + 1

fun label_of(p: Player): str
    ret p.tag.label

fun crown(name: str)
    champion = Player(name: name, tag: Tag(label: "crown"))

fun w(): num
    -- left-out text is "", never missing
    dec empty: Player
    log("empty =>", empty)
    log("empty name is \"\" true =>", empty.name is "")
    dec partial := Player(score: 5)
    log("partial =>", partial)

    -- copies are independent
    dec a := Player(name: "bob", tag: Tag(label: "red", level: 2))
    dec b := a
    b.name = "carl"
    b.tag.label = b.tag.label + "dish"
    log("a bob red =>", a.name, a.tag.label, "b carl reddish =>", b.name, b.tag.label)

    -- a whole pod assigned replaces (and frees) the old text
    a = b
    b.name = "dan"
    log("a carl b dan =>", a.name, b.name)
    a = Player(name: a.name + "?", tag: a.tag)
    log("a carl? reddish =>", a.name, a.tag.label)

    -- passed, returned and changed through ref
    dec m := make("eve")
    log("made eve! 1 =>", m.name, m.score)
    dec r := rename(m)
    log("rename copy: eve! renamed =>", m.name, r.name)
    promote(ref m)
    promote(ref m)
    log("promoted ++ 2 =>", m.tag.label, m.tag.level)
    log("field of a call ++ =>", label_of(m))
    log("field of a returned pod fay! =>", make("fay").name)
    log("logged =>", make("gus"))

    -- globals
    log("global =>", champion)
    crown("hal")
    log("crowned hal crown =>", champion.name, champion.tag.label)
    champion.tag.label = "jade"
    log("global field jade =>", champion.tag.label)

    -- shadowing, and loops that leave early
    dec i := 0
    loop while i < 3
        dec p := Player(name: "loop" + "er")
        say i is 1
            i = i + 1
            skip
        say true
            dec p := Player(name: "inner")
            log("inner =>", p.name)
        log("outer looper =>", p.name)
        i = i + 1
        say i is 3, stop
    log("done 3 =>", i)
    ret 0
