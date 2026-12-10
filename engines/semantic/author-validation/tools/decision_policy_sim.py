#!/usr/bin/env python3
"""PH06-J02 R4 (owner-review PROPOSAL, analysis only): offline estimate of a tie-band highlight policy.
Re-implements the automatic highlight selection on `bbsem eval --decisions` outputs (emphasis, break, tags) and compares
FP32 vs INT8 decisions under (a) the current policy and (b) a tie band: within a phrase, candidates whose emphasis is
within d of the best are tied and the tie goes to the higher Rules importance, then the earlier word.
APPROXIMATE: the simulator compares words by exact text instead of the component's Persian fold key, so it does not
reproduce every current decision (it reports how many example outputs it fails to reproduce). Not a QA criterion.
  decision_policy_sim.py RULES_EVAL.jsonl FP32_DECISIONS.jsonl INT8_DECISIONS.jsonl"""
import json, math, sys
L=lambda p:{j['id']:j for j in map(json.loads,open(p,encoding='utf-8'))}
R=L(sys.argv[1])
THR,RATIO=0.62,0.34
def select(ex, rules, policy, d):
    e=ex['emphasis']; br=ex['break']; fl=ex['tags']; w=ex['words']; n=len(e); hl=[0]*n; a=0
    while a<n:
        b=a
        while b<n and br[b]==0: b+=1
        if b<n: b+=1
        allow=max(1,int(math.floor(RATIO*(b-a)+1e-9)))
        for _ in range(allow):
            cand=[i for i in range(a,b) if not hl[i] and e[i] is not None and e[i]>=THR and not (fl[i]&1) and not (fl[i]&(1<<18))
                  and not any(hl[j] and w[j]==w[i] for j in range(a,b) if j!=i)]
            if not cand: break
            if policy=='current':
                best=None
                for i in cand:
                    if best is None or e[i]>e[best]: best=i
            elif policy=='band':
                m=max(e[i] for i in cand); tie=[i for i in cand if e[i]>=m-d]
                best=sorted(tie,key=lambda i:(-rules[i],i))[0]
            hl[best]=1
        a=b
    return hl
def run(pf,pi,policy,d=0):
    F=L(pf); I=L(pi); flips=words=0; exs=0; mism=0
    for k in F:
        rs=R[k]['scores']
        hf=select(F[k],rs,policy,d); hi=select(I[k],rs,policy,d)
        if policy=='current': mism+= (hf!=F[k]['highlight']) + (hi!=I[k]['highlight'])
        n=sum(x!=y for x,y in zip(hf,hi)); flips+=n; words+=len(hf); exs+= n>0
    return flips,words,round(100*(1-flips/words),3),exs,mism
pf,pi=sys.argv[2],sys.argv[3]
print("current (simulator check: examples not reproduced =",run(pf,pi,'current')[4],")", run(pf,pi,'current')[:4])
for d in (0.005,0.01,0.015,0.02,0.03):
    print("tie-band",d, run(pf,pi,'band',d)[:4])
F=L(pf); ch=0; tot=0
for k in F:
    rs=R[k]['scores']; a=select(F[k],rs,'current',0); b=select(F[k],rs,'band',0.02); ch+=sum(x!=y for x,y in zip(a,b)); tot+=len(a)
print("FP32 decisions changed by tie-band 0.02 vs current:",ch,"of",tot)
