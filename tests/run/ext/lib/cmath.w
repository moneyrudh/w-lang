-- a module wrapping C: its ext funs are qualified for W, and C names for C
ext lib "m"

ext fun sqrtf(x: real): real

fun hypot(a: real, b: real): real
    ret sqrtf(a * a + b * b)
