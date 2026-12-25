"""Uses the simulated knob like a person would: phone page, knob, and stand-in services. usage: e2e.py <mock log> <out dir>"""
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

check('knob answers', until(lambda: go('t=1798282800')['pin']))
check('locked without the code', state() == {'locked': True}); check('settings refused', post('settings', {'city': 'X'}).get('error') == 'locked'); check('to-do refused', post('todo', {'add': 'X'}).get('error') == 'locked')
pin = go()['pin']
for i in range(5): r = post('pin', {'pin': '000000' if pin != '000000' else '111111'})
check('wrong code refused', 'error' in r); check('lock after five', 'Too many' in post('pin', {'pin': go()['pin']}).get('error', '')); check('code changed', go()['pin'] != pin)
time.sleep(60.5)
_, h = req(WEB + '/api/pin', {'pin': go()['pin']}, {'X-Pal': '1'}, raw=True); cookie = h['Set-Cookie'].split(';')[0]; check('right code opens', state().get('online') is True, state())
check('other sites cannot post', 'error' in post('settings', {'city': 'X'}, {})); s = state(); check('three animals, cat first', s['animal'] == 'cat' and sorted(s['animals']) == ['cat', 'cow', 'panda'], s)
check('bad calendar refused', 'error' in post('settings', {'calendar': 'http://cal.example/a'})); check('bad key refused', 'error' in post('settings', {'claude_key': 'hello'}))
post('settings', {'city': 'Nowhereville'}); check('unknown city says so', until(lambda: state()['weather'] == 3))
post('settings', {'city': 'Amst'}); check('weather', until(lambda: state()['weather'] == 2 and state()['city'] == 'Amsterdam, Netherlands'), state())
post('settings', {'calendar': 'webcal://cal.example/moved.ics'}); check('calendar after a redirect', until(lambda: state()['calendar'] == 2 and go()['meets'] == 2), go())
for t in ('Send the invoice', 'Print the slides', 'Büro öffnen'): post('todo', {'add': t})
check('to-dos', state()['tasks'] == ['Send the invoice', 'Print the slides', 'Büro öffnen'], state()['tasks']); check('empty to-do refused', 'error' in post('todo', {'add': '  '}))
post('ask', {'q': 'Why is the sky blue?'}); check('no key: friendly answer', until(lambda: 'key' in state()['answer']))
post('settings', {'claude_key': 'sk-ant-test-123', 'model': 'claude-opus-5-6'}); s = json.dumps(state()); check('key never sent back', 'sk-ant' not in s and '"claude":true' in s.replace(' ', ''))
post('ask', {'q': 'Why is the sky blue?'}); check('busy while thinking', 'error' in post('ask', {'q': 'again'})); check('Claude answers', until(lambda: state()['answer'].startswith('Rayleigh scattering! Blue light')), state()['answer']); shot('answer')
a = log('api.anthropic.com')[-1]; b = json.loads(a['body']); check('Claude request', a['h']['x-api-key'] == 'sk-ant-test-123' and a['h']['anthropic-version'] == '2026-10-21' and 'server-side-fallback-2026-07-01' in a['h']['anthropic-beta'] and b['model'] == 'claude-opus-5-6' and b['fallbacks'] == 'default' and 'temperature' not in b, a)
u = b['messages'][-1]['content']; check('question knows the day', all(x in u for x in ('Budget review', 'Send the invoice', 'Amsterdam', 'Why is the sky blue?')), u)
mock(claude=529); post('ask', {'q': 'And at night?'}); check('busy Claude', until(lambda: 'busy' in state()['answer'])); mock(claude=200)
post('settings', {'model': 'claude-haiku-5-5'}); post('ask', {'q': 'And at night?'}); check('second question', until(lambda: state()['answer'].startswith('Rayleigh'))); a = log('api.anthropic.com')[-1]; b = json.loads(a['body']); check('Haiku: no fallback, remembers the chat', 'fallbacks' not in b and 'anthropic-beta' not in a['h'] and len(b['messages']) == 3, b)
check('Spotify needs an ID', 'error' in post('spotify', {})); post('settings', {'spotify_id': 'abc123'}); url = post('spotify', {})['url']; q = dict(urllib.parse.urlparse(url).query and [x.split('=', 1) for x in urllib.parse.urlparse(url).query.split('&')])
check('sign-in address', url.startswith('https://accounts.spotify.com/authorize?') and q['redirect_uri'] == 'http%3A%2F%2F127.0.0.1%3A8888%2Fcallback' and len(q['code_challenge']) == 43, url)
check('bad code refused', 'error' in post('spotify', {'address': 'http://127.0.0.1:8888/callback?code=bad'})); check('no code refused', 'error' in post('spotify', {'address': 'hello'}))
post('spotify', {}); check('Spotify connects', post('spotify', {'address': 'http://127.0.0.1:8888/callback?code=good-1#_=_'}).get('ok') is True)

f = dict(urllib.parse.parse_qsl(log('/api/token')[-1]['body'])); check('token request', f['code'] == 'good-1' and f['client_id'] == 'abc123' and len(f['code_verifier']) == 64, f)
json.dump({'cookie': cookie, **go()}, open(OUT + '/part1.json', 'w'))
print('memory', go()); print(len(bad), 'failed', bad)
