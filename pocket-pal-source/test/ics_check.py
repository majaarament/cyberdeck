"""Compares the knob's calendar reader with the recurring-ical-events library on random calendars.
usage: ics_check.py <ics_dump binary> [how many]"""
import datetime as dt, random, subprocess, sys, tempfile, zoneinfo
import icalendar, recurring_ical_events
exe, N = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 300
U = dt.timezone.utc
def vtz(name, std, dst, s1, s2):
    f = lambda m: '%s%02d%02d' % ('-' if m < 0 else '+', abs(m) // 60, abs(m) % 60)
    if dst is None: return f'BEGIN:VTIMEZONE\r\nTZID:{name}\r\nBEGIN:STANDARD\r\nTZOFFSETFROM:{f(std)}\r\nTZOFFSETTO:{f(std)}\r\nDTSTART:19700101T000000\r\nEND:STANDARD\r\nEND:VTIMEZONE\r\n'
    return (f'BEGIN:VTIMEZONE\r\nTZID:{name}\r\nBEGIN:DAYLIGHT\r\nTZOFFSETFROM:{f(std)}\r\nTZOFFSETTO:{f(dst)}\r\nDTSTART:{s1[0]}\r\nRRULE:{s1[1]}\r\nEND:DAYLIGHT\r\n'
            f'BEGIN:STANDARD\r\nTZOFFSETFROM:{f(dst)}\r\nTZOFFSETTO:{f(std)}\r\nDTSTART:{s2[0]}\r\nRRULE:{s2[1]}\r\nEND:STANDARD\r\nEND:VTIMEZONE\r\n')
Z = {'America/New_York': vtz('America/New_York', -300, -240, ('20070311T020000', 'FREQ=YEARLY;BYMONTH=3;BYDAY=2SU'), ('20071104T020000', 'FREQ=YEARLY;BYMONTH=11;BYDAY=1SU')),
     'Europe/Berlin': vtz('Europe/Berlin', 60, 120, ('19700329T020000', 'FREQ=YEARLY;BYMONTH=3;BYDAY=-1SU'), ('19701025T030000', 'FREQ=YEARLY;BYMONTH=10;BYDAY=-1SU')),
     'Asia/Tokyo': vtz('Asia/Tokyo', 540, None, 0, 0)}
WD = ['MO', 'TU', 'WE', 'TH', 'FR', 'SA', 'SU']
s = lambda d: d.strftime('%Y%m%dT%H%M%S')
R = random.Random(5); bad = total = 0
for case in range(N):
    zones = list(Z); zone = R.choice(zones); out = 'BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:x\r\n' + ''.join(Z.values())
    day = dt.datetime(2026, 1, 1) + dt.timedelta(days=R.randrange(500)); names = 0
    for k in range(R.randrange(1, 6)):
        zone = R.choice(zones); tz = zoneinfo.ZoneInfo(zone)
        st = day - dt.timedelta(days=R.choice([0, 0, 1, 7, 14, 30, 61, 200, 365, 700])) ; st = st.replace(hour=R.randrange(5, 23), minute=R.choice([0, 15, 30]))
        en = st + dt.timedelta(minutes=R.choice([15, 30, 60, 90, 600])); kind = R.randrange(9); w = st.weekday(); rule = ''
        iv = R.choice(['', ';INTERVAL=2', ';INTERVAL=3'])
        if kind == 1: rule = 'FREQ=DAILY' + iv
        if kind == 2: rule = 'FREQ=WEEKLY' + iv + ';BYDAY=' + ','.join(sorted({WD[w], *R.sample(WD, 2)}, key=WD.index)) + R.choice(['', ';WKST=SU', ';WKST=MO'])
        if kind == 3: rule = 'FREQ=WEEKLY' + iv
        if kind == 4: rule = 'FREQ=MONTHLY' + iv
        if kind == 5: rule = 'FREQ=MONTHLY' + iv + f';BYDAY={(st.day - 1) // 7 + 1}{WD[w]}'
        if kind == 6: rule = 'FREQ=YEARLY'
        if kind == 7:
            while st.weekday() > 4 or (st + dt.timedelta(days=3 if st.weekday() == 4 else 1)).month == st.month: st += dt.timedelta(days=1)
            en = st + dt.timedelta(hours=1); rule = 'FREQ=MONTHLY;BYDAY=MO,TU,WE,TH,FR;BYSETPOS=-1'
        if kind == 8: rule = 'FREQ=DAILY;BYDAY=MO,TU,WE,TH,FR'; st += dt.timedelta(days=(7 - w) if w > 4 else 0); en = st + dt.timedelta(minutes=30)
        if rule and R.random() < .3: rule += f';COUNT={R.randrange(1, 40)}'
        elif rule and R.random() < .3: rule += ';UNTIL=' + s((day + dt.timedelta(days=R.randrange(-3, 5), hours=R.randrange(24))).replace(tzinfo=tz).astimezone(U)) + 'Z'
        ev = f'BEGIN:VEVENT\r\nUID:u{k}\r\nDTSTAMP:20260101T000000Z\r\nDTSTART;TZID={zone}:{s(st)}\r\nDTEND;TZID={zone}:{s(en)}\r\n'
        body = ev + (f'RRULE:{rule}\r\n' if rule else ''); near = st.replace(year=day.year, month=day.month, day=day.day)
        cut = rule and R.random() < .3
        if cut: body += f'EXDATE;TZID={zone}:{s(near)}\r\n'
        out += body + f'SUMMARY:Event {k} with a rather long name that must be\r\n  folded over\r\nBEGIN:VALARM\r\nDESCRIPTION:no\r\nTRIGGER:-PT10M\r\nEND:VALARM\r\nEND:VEVENT\r\n'
        if kind in (1, 8) and not cut and not iv and near >= st and near.weekday() < 5 and 'COUNT' not in rule and 'UNTIL' not in rule and R.random() < .5:
            mv = near + dt.timedelta(minutes=45)
            out += ev.replace(s(st), s(mv)).replace(s(en), s(mv + dt.timedelta(minutes=20))) + f'RECURRENCE-ID;TZID={zone}:{s(near)}\r\nSUMMARY:Moved {k}\r\nEND:VEVENT\r\n'
    out += 'END:VCALENDAR\r\n'
    a = day.replace(tzinfo=U) + dt.timedelta(hours=R.randrange(24)); b = a + dt.timedelta(hours=24)
    want = sorted((int(e['DTSTART'].dt.timestamp()), int(e['DTEND'].dt.timestamp()), str(e['SUMMARY'])[:7]) for e in recurring_ical_events.of(icalendar.Calendar.from_ical(out)).between(a, b))
    want = [w for w in want if w[1] > a.timestamp() and w[0] < b.timestamp()]
    with tempfile.NamedTemporaryFile('w', suffix='.ics', newline='') as f:
        f.write(out); f.flush()
        o = subprocess.run([exe, f.name, str(int(a.timestamp())), str(int(b.timestamp())), '0', str(R.choice([1, 7, 1000]))], capture_output=True, text=True)
    got = sorted((int(x), int(y), z[:7]) for x, y, z in (l.split(' ', 2) for l in o.stdout.splitlines()))
    total += len(want)
    if got != want or o.returncode:
        bad += 1
        if bad < 4: print('CASE', case, a, '\n want', want, '\n got ', got, o.stderr[-500:], '\n', out[out.index('BEGIN:VEVENT'):])
print(N, 'calendars,', total, 'meetings,', bad, 'differ'); sys.exit(bad > 0)
