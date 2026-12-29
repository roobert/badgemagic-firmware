"""Exercise the same input and framebuffer protocol as the macOS app."""
import subprocess
import sys


def run(program):
    tick = "500 0 -1 -1"
    commands = [
        tick, "500 0 4 -1 BADGE", "700 2 -1 -1", "300 0 -1 -1",
        "11000 0 -1 -1", "reset", tick, "3000 2 -1 -1", "reset", tick,
        "clear", tick, "100 0 4 -1 " + "X" * 214,
    ]
    for animation in range(9):
        commands += [f"500 0 {animation} -1 SIMULATOR", tick, tick]

    output = subprocess.run(
        [program, "live"], input="\n".join(commands) + "\n", text=True,
        stdout=subprocess.PIPE, timeout=10, check=True,
    )
    frames = [line.split() for line in output.stdout.splitlines()]
    assert len(frames) == len(commands)
    for i, (state, result, security, peak, errors, bits) in enumerate(frames):
        assert len(bits) == 132 and int(bits, 16) >= 0
        assert errors == "0" and result == ("-1" if i == 12 else "0"), commands[i]
    hello, badge = frames[0][-1], frames[1][-1]
    assert hello != badge and int(badge, 16)
    assert frames[3][0] == "0"  # menu
    assert frames[4][-1] == frames[6][-1] == frames[9][-1] == badge
    assert frames[7][0] == "7"  # bootloader
    assert frames[11][-1] == hello
    assert frames[14][-1] != frames[15][-1]  # scrolling
    print(program, "live controls passed")


for executable in sys.argv[1:]:
    run(executable)
