"""Second half, after a restart: settings survive, then every page with the knob. usage: e2e2.py <mock log> <out dir>"""
import json, sys, time, urllib.request, urllib.error, urllib.parse
LOG, OUT = sys.argv[1:]; WEB, BENCH, MOCK = 'http://127.0.0.1:8080', 'http://127.0.0.1:8082', 'http://127.0.0.1:9000'; cookie = ''; bad = []
def req(u, body=None, h={}, raw=False):
    r = urllib.request.Request(u, None if body is None else json.dumps(body).encode(), {'Content-Type': 'application/json', **({'Cookie': cookie} if cookie else {}), **h})
    with urllib.request.urlopen(r, timeout=20) as f: d = f.read(); return (d, f.headers) if raw else json.loads(d)
def post(p, b, h={'X-Pal': '1'}): return req(WEB + '/api/' + p, b, h)
state = lambda: req(WEB + '/api/state')
def go(q=''): time.sleep(.15); return json.loads(req(BENCH + '/go?' + q, raw=True)[0])
def check(name, ok, info=''): print('ok  ' if ok else 'FAIL', name, info if not ok else ''); ok or bad.append(name)
def until(f, s=15):
    t = time.time()
    while time.time() - t < s:
        try:
            if f(): return True
        except (OSError, KeyError): pass
        time.sleep(.3)
    return False
def shot(n):
    time.sleep(.9); d = req(BENCH + '/shot', raw=True)[0]
    with open(f'{OUT}/{n}.ppm', 'wb') as o:
        o.write(b'P6 480 480 255\n' + b''.join(bytes(((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31)) for v in memoryview(d).cast('H')))
log = lambda p: [x for x in map(json.loads, open(LOG)) if p in x['p']]
mock = lambda **k: req(MOCK + '/set?s=' + urllib.parse.quote(json.dumps(k)))


def step(n):
    for _ in range(abs(n)): go('turn=%d' % (1 if n > 0 else -1))
cookie = json.load(open(OUT + '/part1.json'))['cookie']
check('starts again', until(lambda: go('t=1798282800')['pin'])); s = state()
check('settings and sign-in survive a restart', s.get('claude') and s['spotify'] and s['spotify_id'] == 'abc123' and len(s['tasks']) == 3 and s['model'] == 'claude-haiku-5-5', s)
check('meetings and weather return', until(lambda: go()['meets'] == 2 and state()['weather'] == 2)); step(1); shot('1-hello')
step(2); check('cover art arrives', until(lambda: go()['cover'] == 1)); time.sleep(1); shot('2-music')
n = len(log('/v1/me/player')); go('press=1'); go('turn=1'); check('knob skips a song', until(lambda: log('/me/player/next'))); check('new song is fetched', until(lambda: log('i.scdn.co/image/1'))); time.sleep(1); shot('3-next-song')
go('tap=240,300'); check('tap pauses', until(lambda: log('/me/player/pause'))); go('tap=240,300'); check('tap plays', until(lambda: log('/me/player/play')))
req(MOCK + '/accounts.spotify.com/api/token', {}); check('expired sign-in renews itself', until(lambda: any('refresh_token' in x['body'] for x in log('/api/token')))); time.sleep(5)
check('newest sign-in is kept', log('/v1/me/player')[-1]['h']['authorization'] == 'Bearer tok' + str(req(MOCK + '/set?s=' + urllib.parse.quote('{}'))['token']))
mock(nothing=True); check('nothing playing', until(lambda: go()['cover'] == 0)); mock(nothing=False)
step(1); shot('4-weather'); step(1); shot('5-meeting')
go('tap=240,300'); check('pocket briefing', until(lambda: any('exactly three' in x['body'] and 'Budget review' in x['body'] and 'the numbers' in x['body'] for x in log('api.anthropic.com')))); time.sleep(2.5); shot('6-briefing')
go('press=1'); step(1); time.sleep(.5); go('tap=240,300'); check('to-do is eaten', until(lambda: len(state()['tasks']) == 2 and len(state()['done']) == 1), state()); shot('7-todo')
post('todo', {'remove': 0}); check('to-do removed on the phone', len(state()['tasks']) == 1)
go('t=%d' % (1798282800 + 905)); time.sleep(2); shot('8-herald')
for a in ('panda', 'cow', 'cat'): post('settings', {'animal': a}); time.sleep(1.2); shot('9-' + a)
m0 = go()
for i in range(12): post('settings', {'animal': ('cow', 'cat')[i % 2]}); go('refresh=1'); time.sleep(.7)
time.sleep(5); m1 = go(); check('no memory leak', m0['big'] - m1['big'] < 120000 and m0['fast'] - m1['fast'] < 9000, (m0, m1)); print('memory', m1); print(len(bad), 'failed', bad)
