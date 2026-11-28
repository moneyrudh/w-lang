-- more places a pod with text goes: refs to its fields, globals without a value, leaving
-- blocks early while a pod shadows another
pod Memo
    text: str
    page: num

pod Book
    title: str
    memo: Memo

dec shelf: Book

fun grow(s: ref str)
    s = s + "!"

fun named(title: str): Book
    ret Book(title: title, memo: Memo(text: "about " + title))

fun stamp(b: ref Book)
    b.memo.page = b.memo.page + 1
    grow(ref b.title)

-- ret from inside a block where a pod shadows a parameter
fun first_word(b: Book): str
    say true
        dec b := Book(title: "inner")
        ret b.title
    ret b.title

fun w(): num
    log("empty global =>", shelf)
    shelf.title = "atlas"
    stamp(ref shelf)
    stamp(ref shelf)
    log("global atlas!! 2 =>", shelf.title, shelf.memo.page)

    dec b := named("dune")
    grow(ref b.memo.text)
    log("about dune! =>", b.memo.text)
    say named("emma").memo.text is "about emma"
        log("condition on a returned pod's field true =>", true)
    log("ret from an inner block inner =>", first_word(b))

    -- stop from a block where a pod shadows the loop's pod
    dec i := 0
    loop forever
        dec b := named("loop")
        say true
            dec b := named("deeper")
            say i is 2, stop
            log("deeper =>", b.title)
        log("loop =>", b.title)
        i = i + 1
    log("stopped at 2 =>", i, "outer dune =>", b.title)
    ret 0
