#!/usr/bin/env python3
"""Compile times of GCC, Clang, FTLC and bubble-ftlc.  bench.py WORKDIR ROUNDS [name...]; settings in WORKDIR/bench.json"""
import os, sys, time, random, json, subprocess
from concurrent.futures import ThreadPoolExecutor
W = os.path.abspath(sys.argv[1]); rounds = int(sys.argv[2]); only = sys.argv[3:]
C = json.load(open(W + '/bench.json')); random.seed(11); jobs = os.cpu_count()
E = dict(os.environ, FTLC_NOCACHE='1'); E.pop('FTLC_CACHE', None); E.pop('SDKROOT', None)
D = W + '/out'; os.makedirs(D, exist_ok=True); R = W + '/' + C.get('results', 'raw.json')
T = json.load(open(R)) if os.path.exists(R) else {}
cxx = lambda f: f.endswith(('.cpp', '.cc'))

def sh(c):
    r = subprocess.run(c, env=E, cwd=W, stdin=-3, stdout=-3, stderr=subprocess.PIPE)
    if r.returncode: sys.exit(f'{c[:6]}: {r.stderr[-600:]}')

def build(k, n, o):
    p = C['projects'][n]; std = lambda f: ['-std=c++23'] if cxx(f) else []; tool = C['compilers'][k]
    s = time.perf_counter()
    if isinstance(tool, str):  # an ftlc: one command
        sh([tool, '-w', o, *std(p['files'][0]), *p['flags'], *p['files'], '-o', f'{D}/{n}-{k}'])
    else:  # GCC or Clang: one process per file, as make -j does, then a link
        objs = [f'{D}/{n}-{k}-{i}.o' for i in range(len(p['files']))]
        with ThreadPoolExecutor(jobs) as ex:
            list(ex.map(lambda x: sh([tool[cxx(x[0])], '-w', o, *std(x[0]), *p['flags'], '-c', x[0], '-o', x[1]]), zip(p['files'], objs)))
        sh([tool[cxx(p['files'][0])], *objs, '-o', f'{D}/{n}-{k}'])
    return time.perf_counter() - s

cases = [(n, o) for n in C['projects'] for o in ('-O0', '-O3') if not only or n in only]
fast = [k for k, v in C['compilers'].items() if isinstance(v, str)]
for n, o in cases:
    for k in fast: build(k, n, o)
for r in range(rounds):
    for n, o in random.sample(cases, len(cases)):
        todo = [k for k in C['compilers'] if k not in C['projects'][n].get('skip', []) for _ in range(3 if k in fast else 1)]
        random.shuffle(todo)
        for k in todo: T.setdefault(f'{n} {o}', {}).setdefault(k, []).append(round(build(k, n, o), 5))
        json.dump(T, open(R, 'w'))
    print('round', r + 1, 'load %.1f' % os.getloadavg()[0], flush=True)
