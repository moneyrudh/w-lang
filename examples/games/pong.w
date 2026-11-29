-- Pong, in W. Left paddle: W / S. Right paddle: up / down arrows.
-- First to 5 wins; Enter starts a new game. Needs raylib (brew install raylib).
--
--     wlang run examples/games/pong.w
use raylib

dec width := 800
dec height := 450
dec paddle_width := 12.0
dec paddle_height := 80.0
dec paddle_speed := 380.0
dec ball_size := 12.0
dec ball_speed := 320.0
dec winning_score := 5

pod Paddle
    x: real
    y: real
    score: num

pod Ball
    x: real
    y: real
    dx: real
    dy: real

-- a new ball from the middle, toward the left (-1) or the right (1)
fun serve(direction: real): Ball
    dec dy := raylib.random(-150, 150)
    ret Ball(x: (width - ball_size) / 2, y: (height - ball_size) / 2, dx: direction * ball_speed, dy: dy)

fun move(p: ref Paddle, up: num, down: num, dt: real)
    say raylib.is_down(up), p.y = p.y - paddle_speed * dt
    say raylib.is_down(down), p.y = p.y + paddle_speed * dt
    say p.y < 0, p.y = 0
    say p.y > height - paddle_height, p.y = height - paddle_height

fun hits(b: Ball, p: Paddle): bool
    ret b.x < p.x + paddle_width and b.x + ball_size > p.x and b.y < p.y + paddle_height and b.y + ball_size > p.y

-- off a paddle: back the other way, a little faster, and steeper the further from its middle
fun bounce(b: ref Ball, p: Paddle)
    b.dx = -b.dx * 1.05
    b.dy = b.dy + (b.y + ball_size / 2 - (p.y + paddle_height / 2)) * 5

fun draw(left: Paddle, right: Paddle, ball: Ball, winner: str)
    raylib.begin_frame()
    raylib.clear(raylib.black)
    dec y := 0
    loop while y < height
        raylib.rect(width / 2 - 2, y, 4, 15, raylib.dark_gray)
        y = y + 30
    raylib.rect(left.x, left.y, paddle_width, paddle_height, raylib.white)
    raylib.rect(right.x, right.y, paddle_width, paddle_height, raylib.white)
    raylib.rect(ball.x, ball.y, ball_size, ball_size, raylib.yellow)
    raylib.number(left.score, width / 2 - 70, 20, 50, raylib.white)
    raylib.number(right.score, width / 2 + 40, 20, 50, raylib.white)
    say winner is ""
        raylib.text("W / S", 20, height - 30, 20, raylib.gray)
        raylib.text("up / down", width - 120, height - 30, 20, raylib.gray)
    else
        dec message := winner + " wins! Enter to play again"
        raylib.text(message, (width - raylib.text_width(message, 30)) / 2, height / 2 - 15, 30, raylib.green)
    raylib.end_frame()

fun w()
    raylib.open(width, height, "W Pong")
    dec left := Paddle(x: 30, y: (height - paddle_height) / 2)
    dec right := Paddle(x: width - 30 - paddle_width, y: (height - paddle_height) / 2)
    dec ball := serve(1)
    dec winner := ""

    loop while raylib.is_open()
        dec dt := raylib.frame_time()
        say winner is ""
            move(ref left, raylib.key_w, raylib.key_s, dt)
            move(ref right, raylib.key_up, raylib.key_down, dt)
            ball.x = ball.x + ball.dx * dt
            ball.y = ball.y + ball.dy * dt

            -- the top and bottom walls
            say ball.y < 0
                ball.y = 0
                ball.dy = -ball.dy
            say ball.y > height - ball_size
                ball.y = height - ball_size
                ball.dy = -ball.dy

            -- the paddles
            say ball.dx < 0 and hits(ball, left), bounce(ref ball, left)
            say ball.dx > 0 and hits(ball, right), bounce(ref ball, right)

            -- a point, and a new ball toward the player who lost it
            say ball.x + ball_size < 0
                right.score = right.score + 1
                ball = serve(-1)
            say ball.x > width
                left.score = left.score + 1
                ball = serve(1)

            say left.score is winning_score, winner = "Left"
            say right.score is winning_score, winner = "Right"
        else
            say raylib.was_pressed(raylib.key_enter)
                left.score = 0
                right.score = 0
                winner = ""
                ball = serve(1)

        draw(left, right, ball, winner)
    raylib.close()
