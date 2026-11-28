-- pods named like parts of the generated runtime (W__temps_free, W__temp, W__push, ...) still
-- get functions of their own
pod temps
    label: str

pod temp
    label: str

pod push
    n: num

fun w(): num
    dec a := temps(label: "a")
    dec b := temp(label: "b")
    a = temps(label: a.label + b.label)
    log("temps ab =>", a, "temp b =>", b, "push 1 =>", push(n: 1))
    ret 0
