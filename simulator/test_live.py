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


def preview(program):
    # A full frame and an even-length animation, including a non-byte-aligned
    # frame boundary. Ordinary ticks and rejected commands must not export data.
    left = '001' + '000' * 43
    right = '000' * 43 + '400'
    commands = ['500 0 9 -1 ' + left, '500 0 9 -1 ' + (left + right) * 14,
                '500 0 9 -1 ' + '800' * 44, '500 0 -1 -1', '500 0 4 -1 ' + 'X' * 213]
    commands.extend(f'500 0 {effect} -1 TEST' for effect in range(9))
    output = subprocess.run([program, 'preview'], input='\n'.join(commands) + '\n',
                            text=True, capture_output=True, timeout=10, check=True)
    frames = [line.split() for line in output.stdout.splitlines()]
    assert len(frames) == len(commands)
    assert len(frames[2]) == len(frames[3]) == 6 and frames[2][1] == '-1'
    for i, chunks, mode in [(0, 6, 0x44), (1, 154, 0x75), (4, 160, 0x44)]:
        data = bytes.fromhex(frames[i][6])
        assert data[:6] == b'wang\0\0' and data[8] == mode
        assert int.from_bytes(data[16:18], 'big') == chunks
        assert len(data) % 16 == 0 and not any(data[64+chunks*11:])
    for effect, frame in enumerate(frames[5:]):
        assert bytes.fromhex(frame[6])[8] == (0x44 if effect == 4 else 0x70 | effect)
    raw = bytes.fromhex(frames[1][6])[64:]
    assert raw[0] == 128 and raw[10*11+10] == 1
    print(program, 'preview packets passed')


for executable in sys.argv[1:]:
    preview(executable)

for program in sys.argv[1:]:
    frames = ''.join((pixel + '000' * 43) * 8 for pixel in ('001', '002', '004'))
    output = subprocess.check_output([program, 'preview'], text=True, timeout=5,
        input=f'500 0 10 -1 {frames}\n500 0 10 -1 {frames[:264]}\n')
    good, bad = output.splitlines()
    data = bytes.fromhex(good.split()[6])
    assert data[8:11] == b'uuu' and data[16:22] == b'\x00,' * 3
    assert all(data[64 + i * 44 * 11 + i] == 128 for i in range(3))
    assert bad.split()[1] == '-1'
