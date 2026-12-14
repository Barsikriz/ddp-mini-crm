#!/usr/bin/env python3
"""DDP CRM acceptance fixtures and HTTP tests, Python standard library only."""
import argparse
import csv
import io
import json
from collections import Counter, defaultdict
from datetime import datetime, timedelta, timezone
from decimal import Decimal, ROUND_HALF_UP
from pathlib import Path
from urllib.request import Request, urlopen
from urllib.parse import urlencode
from time import perf_counter
from urllib.error import HTTPError
from uuid import uuid4

STAGES = ['new', 'qualified', 'proposal', 'won', 'lost']
PREV = {'qualified': 'new', 'proposal': 'qualified', 'won': 'proposal', 'lost': 'proposal'}
LHEAD = ['lead_id', 'source', 'created_at', 'stage']
HHEAD = ['lead_id', 'stage', 'ts']
SRC = ['site', 'ads', 'call']
BASE = datetime(2026, 12, 1, 10, tzinfo=timezone.utc)

def iso(t):
    return t.isoformat().replace('+00:00', 'Z')

def rounded(v):
    return float(Decimal(v).quantize(Decimal('0.01'), rounding=ROUND_HALF_UP))

def pct(a, b):
    return rounded(Decimal(100)*a/b) if b else None

def csv_bytes(header, rows):
    f = io.StringIO(newline='')
    w = csv.writer(f, lineterminator='\n'); w.writerow(header); w.writerows(rows)
    return f.getvalue().encode('utf-8')

def generate(root):
    t1 = root/'T1'; t2 = root/'T2'; golden = t1/'golden'
    for p in (t1, t2, golden): p.mkdir(parents=True, exist_ok=True)
    leads, history, visits = [], [], []
    for i in range(200):
        lid = 20001+i
        source = SRC[i%3]
        final = ['new']*2+['qualified']*2+['proposal']*2+['won']*3+['lost']
        final = final[i%10]
        path = STAGES[:STAGES.index(final)+1] if final in STAGES[:3] else STAGES[:3]+[final]
        created = BASE+timedelta(days=i%5, minutes=i)
        leads.append((lid,source,iso(created),final))
        t = created
        for j, stage in enumerate(path):
            history.append((lid,stage,iso(t)))
            seconds = (j+1)*3600+(i%4)*900 if j+1<len(path) else None
            visits.append((lid,source,stage,seconds))
            if seconds is not None: t += timedelta(seconds=seconds)
    (t1/'leads.csv').write_bytes(csv_bytes(LHEAD,leads))
    (t1/'lead_stages.csv').write_bytes(csv_bytes(HHEAD,history))
    def funnel(source=None, date_from=None):
        ids = {l[0] for l in leads if (source is None or l[1]==source) and (date_from is None or l[2][:10]>=date_from)}
        now = Counter(l[3] for l in leads if l[0] in ids)
        reached = defaultdict(set); durations = defaultdict(dict)
        for lid, _, stage, seconds in visits:
            if lid not in ids: continue
            reached[stage].add(lid)
            if seconds is not None:
                durations[stage][lid] = durations[stage].get(lid,0)+seconds
        return [dict(stage=s,count=now[s],reached_count=len(reached[s]),
                     conversion_percent=(100.0 if reached[s] else None) if s=='new' else pct(len(reached[s]),len(reached[PREV[s]])),
                     avg_duration_hours=rounded(Decimal(sum(durations[s].values()))/(3600*len(durations[s]))) if durations[s] else None) for s in STAGES]
    all_f = funnel(); by_source = {s:funnel(s) for s in SRC}
    source_report = [dict(source=s,total=f[0]['reached_count'],qualified=f[1]['reached_count'],proposal=f[2]['reached_count'],won=f[3]['reached_count'],lost=f[4]['reached_count'],conversion_percent=pct(f[3]['reached_count'],f[0]['reached_count'])) for s,f in by_source.items()]
    (golden/'funnel.csv').write_bytes(csv_bytes(['stage','leads_cnt','conv_from_prev'],[(r['stage'],r['reached_count'],r['conversion_percent']) for r in all_f]))
    (golden/'stage_duration.csv').write_bytes(csv_bytes(['stage','avg_duration_hours'],[(r['stage'],r['avg_duration_hours']) for r in all_f]))
    (golden/'sources.csv').write_bytes(csv_bytes(list(source_report[0]),[list(r.values()) for r in source_report]))
    (golden/'expected.json').write_text(json.dumps({'funnel':all_f,'sources':source_report,'filtered':by_source,'dateFrom':funnel(date_from='2026-12-04')},indent=2),encoding='utf-8')
    cases = {
        'skip': ([(30001,'site',iso(BASE),'won')],[(30001,'new',iso(BASE)),(30001,'won',iso(BASE+timedelta(hours=1)))]),
        'source': ([(30002,'unknown',iso(BASE),'new')],[(30002,'new',iso(BASE))]),
        'date': ([(30003,'site','2026-99-99','new')],[(30003,'new',iso(BASE))]),
        'missing': ([(30004,'site',iso(BASE),'new')],[]),
        'stage': ([(30005,'site',iso(BASE),'invalid')],[(30005,'invalid',iso(BASE))]),
        'early': ([(30006,'site',iso(BASE),'new')],[(30006,'new',iso(BASE-timedelta(hours=1)))]),
        'conflict': ([(20001,'ads',iso(BASE),'new')],[(20001,'new',iso(BASE))]),
    }
    for name,(l,h) in cases.items():
        (t2/f'{name}_leads.csv').write_bytes(csv_bytes(LHEAD,l))
        (t2/f'{name}_history.csv').write_bytes(csv_bytes(HHEAD,h))
    return all_f, source_report, by_source, funnel(date_from='2026-12-04'), visits

class API:
    def __init__(self, base): self.base=base.rstrip('/')
    def call(self,path,expected=200,method='GET',headers=None,data=None):
        req=Request(self.base+path, data=data, headers=headers or {},method=method)
        try:
            with urlopen(req,timeout=15) as r: code,body=r.status,r.read()
        except HTTPError as e: code,body=e.code,e.read()
        assert code==expected, f'{method} {path}: expected {expected}, got {code}: {body[:500]!r}'
        return body
    def obj(self,*a,**kw): return json.loads(self.call(*a,**kw))
    def upload(self,l,h,expected=200,role='admin'):
        boundary='DDP'+uuid4().hex; data=b''
        for key,p in [('file',l),('history',h)]:
            if p is None: continue
            data += (f'--{boundary}\r\nContent-Disposition: form-data; name="{key}"; filename="{p.name}"\r\nContent-Type: text/csv\r\n\r\n').encode()+p.read_bytes()+b'\r\n'
        data += f'--{boundary}--\r\n'.encode()
        return self.obj('/api/import',expected,method='POST',headers={'Content-Type':f'multipart/form-data; boundary={boundary}','X-User-Role':role},data=data)

def compare(actual,expected,key):
    assert len(actual)==len(expected), (actual,expected)
    idx={r[key]:r for r in actual}
    for exp in expected:
        for k,v in exp.items():
            a=idx[exp[key]][k]
            assert a==v, f'{exp[key]} / {k}: {a!r} != {v!r}'

def run(root,base,fixture,snapshot_out=None):
    all_f, sources, filtered, dated, visits=fixture
    a=API(base); t1=root/'T1'; t2=root/'T2'; l=t1/'leads.csv'; h=t1/'lead_stages.csv'
    a.obj('/health'); assert a.obj('/api/leads')==[], 'Database must be empty; use ddp_crm_test, not demo DB.'
    print('PASS: health / empty database')
    r=a.upload(l,h); assert r['accepted_count']==200 and not r['duplicate'],r
    print('PASS: T1 import (200)')
    r=a.upload(l,h); assert r['accepted_count']==0 and r['duplicate'],r
    assert len(a.obj('/api/leads'))==200
    print('PASS: duplicate import')
    for path, golden, key in [('/api/reports/funnel',all_f,'stage'),('/api/reports/sources',sources,'source')]:
        elapsed=[]
        for _ in range(5):
            start=perf_counter(); actual=a.obj(path); elapsed.append(perf_counter()-start)
            compare(actual,golden,key)
        assert max(elapsed)<=2, f'NFR-01 {path}: {max(elapsed):.3f} s'
        print(f'PASS: NFR-01 {path}: max {max(elapsed)*1000:.2f} ms (5 HTTP requests)')
    print('PASS: golden funnel / duration / sources')
    for source,f in filtered.items(): compare(a.obj('/api/reports/funnel?source='+source),f,'stage')
    compare(a.obj('/api/reports/funnel?dateFrom=2026-12-04'),dated,'stage')
    a.call('/api/reports/funnel?dateFrom=2026-99-99',400)
    print('PASS: filters / invalid date')
    c=list(csv.DictReader(io.StringIO(a.call('/api/reports/export').decode('utf-8'))))
    j=a.obj('/api/reports/export?format=json')
    expected=Counter((lid,stage,sec,src) for lid,src,stage,sec in visits)
    assert Counter((int(r['lead_id']),r['stage'],Decimal(r['duration']) if r['duration'] else None,r['source']) for r in c)==expected
    assert Counter((r['lead_id'],r['stage'],r['duration'],r['source']) for r in j)==expected
    snapshot=a.call('/api/1c/snapshot')
    if snapshot_out:
        snapshot_out.parent.mkdir(parents=True,exist_ok=True)
        snapshot_out.write_bytes(snapshot)
        print('T1 snapshot saved:',snapshot_out)
    snap=list(csv.DictReader(io.StringIO(snapshot.decode('utf-8'))))
    assert len(snap)==560 and len({r['stage_id'] for r in snap})==560 and len({r['lead_id'] for r in snap})==200
    print('PASS: CSV / JSON export / snapshot (560)')
    for name in ['skip','source','date','missing','stage','early','conflict']:
        error=a.upload(t2/f'{name}_leads.csv',t2/f'{name}_history.csv',409 if name=='conflict' else 400)
        assert error.get('error') and error['error']!='invalid CSV dataset',error
        print('PASS: T2 '+name+': '+error['error'])
    a.upload(l,h,403,role='analyst')
    assert len(a.obj('/api/leads'))==200
    compare(a.obj('/api/reports/funnel'),all_f,'stage')
    assert len(a.obj('/api/reports/export?format=json'))==560
    print('PASS: access denied / rejected imports did not alter dataset')
    def patch(lid,stage,expected,role='manager',reason=None):
        body={'stage':stage}
        if reason is not None: body['reason']=reason
        return a.obj(f'/api/leads/{lid}/stage',expected,method='PATCH',headers={'Content-Type':'application/json','X-User-Role':role},data=json.dumps(body).encode())
    patch(20001,'won',409); patch(20001,'qualified',200); patch(20001,'new',400)
    patch(20001,'new',403,role='head',reason='test rollback'); patch(20001,'new',200,reason='test rollback')
    patch(20001,'qualified',200); patch(20007,'proposal',409)
    after=list(csv.DictReader(io.StringIO(a.call('/api/1c/snapshot').decode('utf-8'))))
    assert len(after)==563 and len({r['stage_id'] for r in after})==563
    r=[r for r in after if r['lead_id']=='20001']; assert len(r)==4 and r[-1]['stage']=='qualified'
    assert all(x['left_at']==y['entered_at'] for x,y in zip(r,r[1:])) and not r[-1]['left_at']
    assert r[-2]['reason']=='test rollback' and r[-2]['changed_by']=='role:manager'
    print('PASS: FSM / audit / interval continuity')
    # Separate CRUD/ACL cases run after all golden comparisons.
    managers=a.obj('/api/managers'); assert managers, 'Seed at least one synthetic manager'
    owner=managers[0]; owner_id=str(owner['manager_id'])
    def mutate(path,method,role,body,expected):
        headers={'Content-Type':'application/json'}
        if role is not None: headers['X-User-Role']=role
        return a.obj(path,expected,method=method,headers=headers,data=json.dumps(body).encode())
    card={'name':'Acceptance synthetic lead','source':'site','owner_id':owner_id}
    for role in ('analyst','unknown',None):
        mutate('/api/leads','POST',role,card,403)
    created=mutate('/api/leads','POST','manager',card,201)
    lid=created['lead_id']; path=f'/api/leads/{lid}'
    assert created['current_stage']=='new' and created['owner_id']==owner_id
    assert a.obj(path)==created
    updated={**card,'name':'Acceptance edited lead','source':'ads'}
    for role in ('analyst','unknown',None):
        mutate(path,'PUT',role,updated,403)
        patch(lid,'qualified',403,role=role or '')
    edited=mutate(path,'PUT','head',updated,200)
    assert edited['name']==updated['name'] and edited['source']=='ads' and edited['owner_id']==owner_id
    assert a.obj(path)==edited
    mutate(path,'PUT','manager',{**updated,'current_stage':'won'},400)
    mutate('/api/leads','POST','manager',{**card,'source':'unknown'},400)
    mutate('/api/leads','POST','manager',{**card,'owner_id':'9223372036854775807'},400)
    a.call('/api/leads/9007199254740991',404)
    mutate('/api/leads/9007199254740991','PUT','manager',updated,404)
    assert a.obj(path)==edited
    q=urlencode({'source':'ads','manager':owner['name'],'dateFrom':edited['created_at'],'dateTo':edited['created_at']})
    assert [r['lead_id'] for r in a.obj('/api/leads?'+q)]==[lid]
    f={r['stage']:r for r in a.obj('/api/reports/funnel?'+q)}
    assert f['new']['count']==1 and f['new']['reached_count']==1
    assert sum(r['count'] for r in f.values())==1
    assert len(a.obj('/api/reports/export?format=json&'+q))==1
    patch(lid,'qualified',200,role='head')
    patch(lid,'new',403,role='head',reason='denied')
    patch(lid,'new',200,role='manager',reason='verified rollback')
    assert a.obj(path)['current_stage']=='new'
    for role in ('manager','head','analyst','unknown'):
        a.upload(l,h,403,role=role)
    # The admin compatibility role is deliberately retained for the existing UI.
    admin=mutate('/api/leads','POST','admin',{**card,'name':'Admin synthetic lead'},201)
    patch(admin['lead_id'],'qualified',200,role='admin')
    print('PASS: POST / PUT / GET / 404 / invalid references / manager+source+date filters / ACL')
    print('ALL ACCEPTANCE CHECKS PASSED')

if __name__=='__main__':
    p=argparse.ArgumentParser(); p.add_argument('--out',type=Path,default=Path('data/C03')); p.add_argument('--run',action='store_true'); p.add_argument('--url',default='http://127.0.0.1:8080'); p.add_argument('--snapshot-out',type=Path); args=p.parse_args()
    fixture=generate(args.out); print(f'Fixtures generated: {args.out} (200 leads, 560 history rows)')
    if args.run: run(args.out,args.url,fixture,args.snapshot_out)
