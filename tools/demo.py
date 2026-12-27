"""The animation of "badge.py demo": something hungry eats the word MÜLL (German for
trash) and burps, which is spelled RÜLPS.

A frame has 44 columns and stays for 125 ms. The number of frames has to be even,
because a message comes in steps of 8 columns, and all parts of a message together can
have 1280 columns.
"""

COLUMNS, ROWS = 44, 11

# Bold letters, 8 rows high. The rows above are for the dots of the Ü.
LETTERS = {
    "M": ["##....##", "###..###", "########", "##.##.##", "##.##.##", "##....##", "##....##", "##....##"],
    "U": ["##..##", "##..##", "##..##", "##..##", "##..##", "##..##", "######", ".####."],
    "L": ["##...", "##...", "##...", "##...", "##...", "##...", "#####", "#####"],
    "R": ["#####.", "##..##", "##..##", "#####.", "####..", "##.##.", "##..##", "##..##"],
    "P": ["#####.", "##..##", "##..##", "#####.", "##....", "##....", "##....", "##...."],
    "S": [".#####", "##....", "##....", ".####.", "....##", "....##", "....##", "#####."],
    "!": ["##", "##", "##", "##", "##", "..", "##", "##"],
}


def word(text):
    """The pixels of a word as a set of (x, y), and its width."""
    pixels, x = set(), 0
    for letter in text:
        pattern = LETTERS["U" if letter == "Ü" else letter]
        for y, row in enumerate(pattern):
            pixels |= {(x + i, y + 3) for i, c in enumerate(row) if c == "#"}
        if letter == "Ü":
            pixels |= {(x + i, y) for i in (0, 1, 4, 5) for y in (0, 1)}
        x += len(pattern[0]) + 1
    return pixels, x - 1


def eater(mouth):
    """A round head, 11 pixels wide. mouth: 0 closed, 1 half open, 2 wide open."""
    pixels = set()
    for y in range(ROWS):
        for x in range(11):
            dx, dy = x - 5, y - 5
            if dx * dx + dy * dy > 29:
                continue
            gap = {0: False, 1: x >= 5 and abs(dy) * 2 <= dx, 2: x >= 4 and abs(dy) <= dx + 1}[mouth]
            if not gap:
                pixels.add((x, y))
    return pixels - {(5, 2), (6, 2)}  # the eye


def frames():
    trash, _ = word("MÜLL")
    result = []
    # time to read it first, then the word slides into the mouth frame by frame
    for n, mouth in enumerate([0, 1, 2, 1, 0, 1, 2, 1, 0, 1, 2, 1, 0, 0]):
        shift = 14 - max(0, n - 2) * 3
        result.append(eater(mouth) | {(x + shift, y) for x, y in trash if x + shift >= 12})
    return result


def bitmap(render, pixels, width):
    image = render.Bitmap(width)
    for x, y in pixels:
        if 0 <= x < width and 0 <= y < ROWS:
            image[x, y] = True
    return image


def messages(legacy, render):
    eating = render.Bitmap.hconcat([bitmap(render, pixels, COLUMNS) for pixels in frames()])
    burp, width = word("RÜLPS!")
    return [
        legacy.Message(eating, legacy.Mode.ANIMATION, speed=8),
        legacy.Message(bitmap(render, burp, width), legacy.Mode.SCROLL_UP, speed=6),
    ]
