# Independent re-implementation of GPU_MEMORY_ACCEPTANCE_M02.md (written from the criterion text, not from gpu_mem_rule.py)
import csv,sys,json
def ls(xs,ys):
    n=len(xs);mx=sum(xs)/n;my=sum(ys)/n
    return sum((x-mx)*(y-my) for x,y in zip(xs,ys))/sum((x-mx)**2 for x in xs)
def env(vals):
    body=vals[2:]; k=len(body)//25
    wins=[body[i*25:(i+1)*25] for i in range(k)]
    out={}
    for name,f in (("min",min),("max",max)):
        e=[f(w) for w in wins]; xs=[i*25 for i in range(k)]
        g=e[-1]-e[0]; s=ls(xs,e)*100
        out[name]=dict(first=e[0],last=e[-1],growth=round(g,2),slope=round(s,3),grows=(g>=8 and s>=2))
    out["windows"]=k; out["grows"]=out["min"]["grows"] or out["max"]["grows"]; return out
def run(p):
    rows=list(csv.DictReader(open(p)))
    cyc=[r for r in rows if r["phase"]=="cycle"]; ac=[r for r in rows if r["phase"]=="after_close"][0]
    pv=[float(r["private_mb"]) for r in cyc]; ws=[float(r["ws_mb"]) for r in cyc]
    res=dict(n=len(cyc),idx_contiguous=[int(r["i"]) for r in cyc]==list(range(len(cyc))))
    res["priv"]=env(pv);res["ws"]=env(ws);res["priv150"]=env(pv[:150]);res["ws150"]=env(ws[:150])
    lim=max(pv[2:27])+8; res["settled"]=float(ac["private_mb"]); res["settled_limit"]=round(lim,2); res["settled_ok"]=res["settled"]<=lim
    a,b=cyc[2],cyc[-1]; d={k:int(b[k])-int(a[k]) for k in ("threads","handles","gdi","user","modules")}
    res["os_delta"]=d; res["os_ok"]=d["threads"]<=0 and d["handles"]<=8 and d["gdi"]<=0 and d["user"]<=0 and d["modules"]<=0
    res["unmapped_after_close"]=ac["opengl32_mapped"]=="0" and ac["backend_mapped"]=="0"
    res["mapped_all_cycles"]=(all(r["opengl32_mapped"]=="1" for r in cyc), all(r["backend_mapped"]=="1" for r in cyc))
    res["os_ranges"]={k:(min(int(r[k]) for r in cyc[2:]),max(int(r[k]) for r in cyc[2:])) for k in ("threads","handles","gdi","user","modules")}
    res["PASS"]=not(res["priv"]["grows"] or res["ws"]["grows"] or res["priv150"]["grows"] or res["ws150"]["grows"]) and res["settled_ok"] and res["os_ok"] and res["unmapped_after_close"]
    return res
for p in sys.argv[1:]: print(p.split('/')[-1], json.dumps(run(p)))
