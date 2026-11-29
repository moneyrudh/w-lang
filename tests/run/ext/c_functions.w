-- ext fun: C functions called by their C names (D7); ext lib links a library
ext lib "m"

ext fun abs(n: num): num
ext fun sqrtf(x: real): real
ext fun floorf(x: real): real
ext fun puts(text: str): num
ext fun isdigit(c: num): num

fun w(): num
    log("abs 5 =>", abs(-5))
    log("sqrt 3.000000 =>", sqrtf(9))
    log("floor 2.000000 =>", floorf(2.7))
    dec name := "w" + "lang"
    dec written := puts(name)
    log("puts wrote, >= 0 true =>", written >= 0)
    log("isdigit '7' true =>", isdigit('7') != 0)
    -- a C result can go unused
    abs(-3)
    ret 0
