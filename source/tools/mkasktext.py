# mkasktext.py   text of the New Game questions (src/story.c) in the game's own alphabet -> src/story_text.h
#   Codes of the game: 09 30 = start of every text, 0a xx = colour (41 white, 43 gold, 88 blue), 10 30+n = answer n, 03 = new line,
#   07 31 = centre the line, 07 40+n = start at column n (one column = 1/128 of the screen width; a letter is about 1.15 columns)
import os
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__))) + '/'
Q = [  # in the order they are asked: name, explanation lines, answers, confirmation per answer (before, blue part, after)
    ('Story Mode', ['Half as many random battles, with double rewards.', 'Play in Story Mode?'], ['Yes', 'No'],
     [('You chose to play ', 'with Story Mode', '.'), ('You chose to play ', 'without Story Mode', '.')]),
    ('Frame Rate', ['The original game runs at 30 frames per second.', 'Which frame rate do you want to play at?'], ['30 FPS (original)', '60 FPS (smoother)'],
     [('You chose to play at ', '30 FPS', '.'), ('You chose to play at ', '60 FPS', '.')]),
    ('Cheat Shortcuts', ['L3 + Triangle: battle speed. L3 + Circle: invincible.', 'L3 + Square: random battles off.', 'Enable cheat shortcuts?'], ['Yes', 'No'],
     [('Cheat shortcuts will be ', 'enabled', '.'), ('Cheat shortcuts will be ', 'disabled', '.')]),
]


def enc(s): return bytes(c + 0x1a if c < 0x30 else c if c < 0x3a else c + 0x10 if c < 0x40 else c + 0xf for c in s.encode('ascii'))


def answers(lines, ans):
    n = 0x40 + max(4, round((max(map(len, lines)) - max(map(len, ans))) * 1.15 / 2)); assert n < 0x80
    return b'\x03'.join(bytes([7, n, 0x10, 0x30 + i]) + enc(a) for i, a in enumerate(ans))


def text(lines, ans): return b'\x09\x30' + b'\x03'.join(b'\x07\x31' + enc(l) for l in lines) + b'\x03' + answers(lines, ans)


out = []
for name, info, ans, said in Q:
    out.append((name + ': header', b'\x09\x30\x0a\x43\x8f' + enc(name) + b'\x90'))   # brackets and no empty line before the answers: like the stock soundtrack question
    out.append((name + ': question', text(info, ans)))
    for a, (l, m, e) in zip(ans, said):
        l2 = '(You can change this later under Config.)'
        out.append((name + ': confirm ' + a, b'\x09\x30\x07\x31' + enc(l) + b'\x0a\x88' + enc(m) + b'\x0a\x41' + enc(e) + b'\x03\x07\x31' + enc(l2)
                    + b'\x03\x07\x31' + enc('Is this OK?') + b'\x03' + answers([l2], ['Yes', 'No'])))
with open(R + 'src/story_text.h', 'w', newline='\n') as f:
    f.write('// made by tools/mkasktext.py: per question header, question, confirmation of answer 0 and 1\n')
    for i, (c, b) in enumerate(out): f.write('static const u8 k_ask%d[] = { %s, 0 };   // %s\n' % (i, ', '.join('%d' % x for x in b), c))
    f.write('static const u8* const k_askt[%d][4] = {\n' % len(Q) + ''.join('    { %s },\n' % ', '.join('k_ask%d' % (4 * i + j) for j in range(4)) for i in range(len(Q))) + '};\n')
print(len(out), 'texts,', sum(len(b) + 1 for _, b in out), 'bytes')
