-- exit: 1
-- a run-time error in a module's function: the trace names its file
use lib.runner

fun w(): num
    log("answer 42 =>", runner.answer(), "w 40 =>", runner.w())
    log(runner.share(10, 0))
    ret 0
