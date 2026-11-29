-- raylib (https://www.raylib.com) for W: a window, drawing, keys and time.
--
--     use raylib
--
--     fun w()
--         raylib.open(800, 450, "hello")
--         loop while raylib.is_open()
--             raylib.begin_frame()
--             raylib.clear(raylib.black)
--             raylib.text("hello from w", 20, 20, 30, raylib.white)
--             raylib.end_frame()
--         raylib.close()
--
-- Needs raylib installed (brew install raylib). Positions and sizes are in pixels, from the
-- top left corner; times are in seconds.

ext lib "raylib"

-- ==================== colours ====================

pod Color
    r: num
    g: num
    b: num
    a: num

dec white := Color(r: 255, g: 255, b: 255, a: 255)
dec black := Color(r: 0, g: 0, b: 0, a: 255)
dec gray := Color(r: 130, g: 130, b: 130, a: 255)
dec dark_gray := Color(r: 80, g: 80, b: 80, a: 255)
dec red := Color(r: 230, g: 41, b: 55, a: 255)
dec orange := Color(r: 255, g: 161, b: 0, a: 255)
dec yellow := Color(r: 253, g: 249, b: 0, a: 255)
dec green := Color(r: 0, g: 228, b: 48, a: 255)
dec blue := Color(r: 0, g: 121, b: 241, a: 255)
dec purple := Color(r: 200, g: 122, b: 255, a: 255)

-- ==================== keys ====================

dec key_up := 265
dec key_down := 264
dec key_left := 263
dec key_right := 262
dec key_space := 32
dec key_enter := 257
dec key_escape := 256
dec key_w := 87
dec key_a := 65
dec key_s := 83
dec key_d := 68
dec key_p := 80
dec key_r := 82

-- ==================== raylib itself ====================

ext fun InitWindow(width: num, height: num, title: str)
ext fun WindowShouldClose(): bool
ext fun CloseWindow()
ext fun SetTargetFPS(fps: num)
ext fun BeginDrawing()
ext fun EndDrawing()
ext fun GetFrameTime(): real
ext fun GetScreenWidth(): num
ext fun GetScreenHeight(): num
ext fun IsKeyDown(key: num): bool
ext fun IsKeyPressed(key: num): bool
ext fun GetRandomValue(low: num, high: num): num
ext fun MeasureText(text: str, size: num): num

-- raylib.c: the ones that take raylib's structs
ext fun wrl_clear(r: num, g: num, b: num, a: num)
ext fun wrl_rect(x: real, y: real, width: real, height: real, r: num, g: num, b: num, a: num)
ext fun wrl_circle(x: real, y: real, radius: real, r: num, g: num, b: num, a: num)
ext fun wrl_line(x1: real, y1: real, x2: real, y2: real, thickness: real, r: num, g: num, b: num, a: num)
ext fun wrl_text(text: str, x: num, y: num, size: num, r: num, g: num, b: num, a: num)
ext fun wrl_number(n: num, x: num, y: num, size: num, r: num, g: num, b: num, a: num)

-- ==================== the window ====================

-- opens the window, running at 60 frames a second
fun open(width: num, height: num, title: str)
    InitWindow(width, height, title)
    SetTargetFPS(60)

-- false once the window is closed (or Esc is pressed)
fun is_open(): bool
    ret not WindowShouldClose()

fun close()
    CloseWindow()

fun width(): num
    ret GetScreenWidth()

fun height(): num
    ret GetScreenHeight()

-- ==================== a frame ====================

-- every frame's drawing goes between these two
fun begin_frame()
    BeginDrawing()

fun end_frame()
    EndDrawing()

-- seconds since the last frame (multiply speeds by it)
fun frame_time(): real
    ret GetFrameTime()

-- ==================== drawing ====================

fun clear(c: Color)
    wrl_clear(c.r, c.g, c.b, c.a)

fun rect(x: real, y: real, width: real, height: real, c: Color)
    wrl_rect(x, y, width, height, c.r, c.g, c.b, c.a)

fun circle(x: real, y: real, radius: real, c: Color)
    wrl_circle(x, y, radius, c.r, c.g, c.b, c.a)

fun line(x1: real, y1: real, x2: real, y2: real, thickness: real, c: Color)
    wrl_line(x1, y1, x2, y2, thickness, c.r, c.g, c.b, c.a)

fun text(t: str, x: num, y: num, size: num, c: Color)
    wrl_text(t, x, y, size, c.r, c.g, c.b, c.a)

-- a number, as text (a score)
fun number(n: num, x: num, y: num, size: num, c: Color)
    wrl_number(n, x, y, size, c.r, c.g, c.b, c.a)

-- how wide text is when drawn at this size
fun text_width(t: str, size: num): num
    ret MeasureText(t, size)

-- ==================== keys and chance ====================

fun is_down(key: num): bool
    ret IsKeyDown(key)

-- true only on the frame the key goes down
fun was_pressed(key: num): bool
    ret IsKeyPressed(key)

-- a whole number from low to high, both included
fun random(low: num, high: num): num
    ret GetRandomValue(low, high)
