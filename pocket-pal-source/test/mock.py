"""Stand-ins for Open-Meteo, a calendar, Spotify and Claude, for the simulated chip. usage: mock.py <cover.jpg> <log>"""
import json, sys, time, urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
JPG = open(sys.argv[1], 'rb').read(); LOG = open(sys.argv[2], 'a', buffering=1); st = dict(playing=True, n=0, claude=200, token=0, expire=False)
NOW = int(sys.argv[3])
ics = lambda t: time.strftime('%Y%m%dT%H%M%SZ', time.gmtime(t))
class H(BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    def log_message(self, *a): pass
    def out(self, code, body=b'', kind='application/json', chunk=False, **h):
        if not isinstance(body, bytes): body = json.dumps(body).encode()
        self.send_response(code)
        for k, v in h.items(): self.send_header(k.replace('_', '-'), v)
        if code != 204: self.send_header('Content-Type', kind)
        if chunk:
            self.send_header('Transfer-Encoding', 'chunked'); self.end_headers()
            for i in range(0, len(body), 777): c = body[i:i + 777]; self.wfile.write(b'%x\r\n%s\r\n' % (len(c), c))
            self.wfile.write(b'0\r\n\r\n')
        else:
            if code != 204: self.send_header('Content-Length', str(len(body)))
            self.end_headers(); self.wfile.write(body)
    def go(self):
        n = int(self.headers.get('Content-Length') or 0); body = self.rfile.read(n).decode(); u = urllib.parse.urlparse(self.path); q = dict(urllib.parse.parse_qsl(u.query)); p = u.path
        LOG.write(json.dumps(dict(m=self.command, p=p, q=q, body=body, h={k.lower(): v for k, v in self.headers.items()})) + '\n')
        if p == '/set': st.update(json.loads(q['s'])); return self.out(200, st)
        if p.endswith('/v1/search'): return self.out(200, dict(results=[dict(name='Amsterdam', country='Netherlands', latitude=52.374, longitude=4.89)]) if q['name'].startswith('Amst') else {})
        if p.endswith('/v1/forecast'):
            t = [NOW // 3600 * 3600 + 3600 * i for i in range(13)]
            return self.out(200, dict(utc_offset_seconds=3600, current=dict(time=NOW, temperature_2m=6.6, weather_code=61, is_day=1), hourly=dict(time=t, temperature_2m=[5.2] * 13, weather_code=[3] * 13, is_day=[1] * 13)), chunk=True)
        if p == '/cal.example/moved.ics': return self.out(302, b'', Location='http://10.0.2.2:9000/cal.example/real.ics')
        if p.endswith('.ics'):
            ev = ''.join('BEGIN:VEVENT\r\nUID:%d\r\nDTSTART:%s\r\nDTEND:%s\r\nSUMMARY:%s\r\nLOCATION:Blue room\r\nDESCRIPTION:Talk about\r\n  the numbers\r\nEND:VEVENT\r\n' % (i, ics(NOW + d), ics(NOW + d + 1800), s) for i, (d, s) in enumerate([(-90000, 'Yesterday')] * 900 + [(1500, 'Budget review'), (7200, 'Chat with Sam')]))
            return self.out(200, ('BEGIN:VCALENDAR\r\nVERSION:2.0\r\n' + ev + 'END:VCALENDAR\r\n').encode(), 'text/calendar', chunk=True)
        if p == '/accounts.spotify.com/api/token':
            f = dict(urllib.parse.parse_qsl(body)); st['token'] += 1
            if f.get('code') == 'bad': return self.out(400, dict(error='invalid_grant'))
            return self.out(200, dict(access_token='tok%d' % st['token'], token_type='Bearer', expires_in=3600, refresh_token='ref%d' % st['token']))
        if p.startswith('/api.spotify.com/'):
            if self.headers['Authorization'] != 'Bearer tok%d' % st['token']: return self.out(401, dict(error=dict(status=401)))
            if self.command == 'GET':
                if st.get('nothing'): return self.out(204)
                return self.out(200, dict(is_playing=st['playing'], progress_ms=30000, currently_playing_type='track', item=dict(type='track', name='Song %d' % st['n'], duration_ms=200000, artists=[dict(name='The Dumplings')], album=dict(images=[dict(url='https://i.scdn.co/image/%d' % st['n'], width=640, height=640), dict(url='https://i.scdn.co/image/s', width=64, height=64)]))))
            if p.endswith('/next'): st['n'] += 1
            if p.endswith('/previous'): st['n'] -= 1
            if p.endswith('/play'): st['playing'] = True
            if p.endswith('/pause'): st['playing'] = False
            return self.out(204)
        if p.startswith('/i.scdn.co/'): return self.out(200, JPG, 'image/jpeg')
        if p == '/api.anthropic.com/v1/messages':
            time.sleep(1)
            if st['claude'] != 200: return self.out(st['claude'], dict(type='error', error=dict(type='x', message='no')))
            return self.out(200, dict(type='message', model='claude-opus-5-6', stop_reason='end_turn', content=[dict(type='thinking', thinking='', signature='x' * 3000), dict(type='text', text='Rayleigh scattering! **Blue** light bounces around the most.')]), chunk=True)
        self.out(404, {})
    do_GET = do_POST = do_PUT = go
ThreadingHTTPServer(('127.0.0.1', 9000), H).serve_forever()
