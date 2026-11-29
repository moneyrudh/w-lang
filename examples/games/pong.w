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
dec ball_speed := 320.0     -- at the serve; each hit adds 5%, up to max_speed
dec max_speed := 900.0
dec serve_wait := 0.8       -- seconds between a point and the next serve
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

-- a new ball in the middle, toward the left (-1) or the right (1), at a random angle
fun serve(direction: num): Ball
    dec dy := raylib.random(-150, 150)
    ret Ball(x: (width - ball_size) / 2, y: (height - ball_size) / 2, dx: direction * ball_speed, dy: dy)

fun new_game(left: ref Paddle, right: ref Paddle, ball: ref Ball, toward: num)
    left = Paddle(x: 30, y: (height - paddle_height) / 2)
    right = Paddle(x: width - 30 - paddle_width, y: (height - paddle_height) / 2)
    ball = serve(toward)

fun move(p: ref Paddle, up: num, down: num, dt: real)
    say raylib.is_down(up), p.y = p.y - paddle_speed * dt
    say raylib.is_down(down), p.y = p.y + paddle_speed * dt
    say p.y < 0, p.y = 0
    say p.y > height - paddle_height, p.y = height - paddle_height

fun level_with(b: Ball, p: Paddle): bool
    ret b.y < p.y + paddle_height and b.y + ball_size > p.y

-- Did the ball's move this frame (from old_x to where it is now) cross the paddle's face? The
-- whole move is tested, not just where it ended, so a fast ball can't jump through a paddle
-- between two frames
fun hits_left(b: Ball, old_x: real, p: Paddle): bool
    dec face := p.x + paddle_width
    ret b.dx < 0 and old_x >= face and b.x <= face and level_with(b, p)

fun hits_right(b: Ball, old_x: real, p: Paddle): bool
    ret b.dx > 0 and old_x + ball_size <= p.x and b.x + ball_size >= p.x and level_with(b, p)

-- Off a paddle, from its face: back the other way, 5% faster. Where it hit sets the angle: the
-- middle sends it straight, the ends steeply (at most 3/4 of its speed up or down)
fun bounce(b: ref Ball, p: Paddle, face: real)
    b.x = face
    dec speed := b.dx * 1.05
    say speed < 0, speed = -speed
    say speed > max_speed, speed = max_speed
    say b.dx < 0
        b.dx = speed
    else
        b.dx = -speed
    dec from_middle := (b.y + ball_size / 2 - (p.y + paddle_height / 2)) / (paddle_height / 2)   -- -1 to 1
    b.dy = from_middle * speed * 0.75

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
    dec left: Paddle
    dec right: Paddle
    dec ball: Ball
    new_game(ref left, ref right, ref ball, 1)
    dec wait := serve_wait
    dec winner := ""

    loop while raylib.is_open()
        -- a long frame (the window being dragged) counts as a short one: nothing jumps
        dec dt := raylib.frame_time()
        say dt > 1.0 / 30, dt = 1.0 / 30

        say winner is ""
            move(ref left, raylib.key_w, raylib.key_s, dt)
            move(ref right, raylib.key_up, raylib.key_down, dt)
            say wait > 0
                wait = wait - dt
            else
                dec old_x := ball.x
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
                say hits_left(ball, old_x, left), bounce(ref ball, left, left.x + paddle_width)
                say hits_right(ball, old_x, right), bounce(ref ball, right, right.x - ball_size)

                -- a point: a new ball toward the player who lost it, after a moment
                say ball.x + ball_size < 0
                    right.score = right.score + 1
                    ball = serve(-1)
                    wait = serve_wait
                say ball.x > width
                    left.score = left.score + 1
                    ball = serve(1)
                    wait = serve_wait

            say left.score is winning_score, winner = "Left"
            say right.score is winning_score, winner = "Right"
        else
            say raylib.was_pressed(raylib.key_enter)
                -- the next game serves toward whoever lost this one
                dec toward := 1
                say winner is "Right", toward = -1
                new_game(ref left, ref right, ref ball, toward)
                wait = serve_wait
                winner = ""

        draw(left, right, ball, winner)
    raylib.close()
