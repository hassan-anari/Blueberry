#!/usr/bin/env python3
"""PH06-H-QA01: independent per-utterance text identity of the author's exact-SHA module outputs (evidence artifact
16298921246 bench_runs.zip) with the frozen PR #7 runs (03a0212, t4b4), and token-level diff of every differing file.
    python qa_textid.py PR7_DIR RUNS_DIR   (PR7_DIR: <set>__<pr7 pack>.jsonl.gz + fleurs_long.ref.jsonl)"""
import os
PR7, RUNS = (__import__("sys").argv[1:3] + ["pr7", "br"])[:2]
import json,gzip,difflib,sys,unicodedata
M={'bb.asr.fa.shenava-rizeh-v1.5':'shenava-rizeh-v1.5-tzf','bb.asr.fa.shenava-rizeh-v1.6':'shenava-rizeh-v1.6-tzf','bb.asr.fa.tinyasr-en-fa':'tinyasr-en-fa'}
refs={json.loads(l)['id']:json.loads(l) for l in open(os.path.join(PR7,'fleurs_long.ref.jsonl'),encoding='utf-8')}
out=[]
for s in ['cv_test400','fleurs_core','fleurs_long']:
  for bm,pm in M.items():
    a={}
    for l in open(os.path.join(RUNS,f'{s}__{bm}__t4b4.jsonl'),encoding='utf-8'):
      j=json.loads(l)
      if 'id' not in j: continue
      a[j['id']]=j['result']['text'] if j.get('result') else None
    b={}
    for l in gzip.open(os.path.join(PR7,f'{s}__{pm}.jsonl.gz'),'rt',encoding='utf-8'):
      j=json.loads(l)
      if 'id' not in j: continue
      b[j['id']]=j['result']['text'] if j.get('result') else None
    same=sum(1 for k in b if a.get(k)==b[k]); 
    out.append(f'{s:12} {bm:32} ids {len(a)}/{len(b)} identical {same}/{len(b)} missing {len(set(b)-set(a))}')
    if s=='fleurs_long':
      for k in sorted(b):
        if a.get(k)!=b[k]:
          wa=a[k].split(); wb=b[k].split()
          sm=difflib.SequenceMatcher(a=wb,b=wa,autojunk=False)
          ops=[(t,' '.join(wb[i1:i2]),' '.join(wa[j1:j2])) for t,i1,i2,j1,j2 in sm.get_opcodes() if t!='equal']
          out.append(f'  DIFF {k} audio_s={refs.get(k,{}).get("audio_s", "?")} pr7_words={len(wb)} module_words={len(wa)} edits={len(ops)}')
          for t,x,y in ops: out.append(f'    {t}: PR7[{x}] -> MODULE[{y}]')
print('\n'.join(out))
