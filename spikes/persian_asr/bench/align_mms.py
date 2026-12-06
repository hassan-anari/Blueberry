#!/usr/bin/env python3
"""Reference word timings by forced alignment (DEV-ONLY tooling; needs torch/torchaudio 2.8 + uroman; never shipped).

  python align_mms.py --fixtures FX --set fleurs_core --out ../data/align/fleurs_core.mms.jsonl

Aligner: torchaudio.pipelines.MMS_FA (Pratap et al., multilingual wav2vec2 CTC aligner, CC-BY-NC-4.0 *weights used only to
produce reference timings*, not distributed in any Blueberry build) over the uroman romanisation of the *reference*
transcript. This is an independent machine reference, not human word annotation; MMS-FA alignment error itself is
typically a few tens of ms and is part of the reported error. Words are the bb_norm base-normalised reference words
(numbers kept as written), so engines are matched to them after the same normalisation.
"""
import argparse, json, os, re, sys, wave

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bb_norm as N


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--fixtures", required=True)
    ap.add_argument("--set", default="fleurs_core")
    ap.add_argument("--out", required=True)
    ap.add_argument("--limit", type=int, default=0)
    a = ap.parse_args()
    import torch, torchaudio, uroman
    torch.set_num_threads(max(1, os.cpu_count() or 1))
    b = torchaudio.pipelines.MMS_FA
    model = b.get_model(with_star=False).eval()
    dic = b.get_dict(star=None)
    ur = uroman.Uroman()
    refs = [json.loads(l) for l in open(os.path.join(a.fixtures, a.set + ".ref.jsonl"), encoding="utf-8")]
    if a.limit:
        refs = refs[: a.limit]
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    with open(a.out, "w", encoding="utf-8") as out:
        for k, r in enumerate(refs):
            words = N.norm(r["ref"], use_itn=False).split()
            roms = []
            for w in words:
                rw = re.sub(r"[^a-z']", "", ur.romanize_string(w).lower())
                roms.append(rw if rw else None)
            keep = [i for i, x in enumerate(roms) if x]
            with wave.open(os.path.join(a.fixtures, r["wav"])) as wf:
                pcm = wf.readframes(wf.getnframes())
            x = torch.frombuffer(bytearray(pcm), dtype=torch.int16).float().div(32768.0).unsqueeze(0)
            with torch.inference_mode():
                em, _ = model(x)
            tokens = [dic[c] for i in keep for c in roms[i]]
            try:
                al, scores = torchaudio.functional.forced_align(em, torch.tensor([tokens], dtype=torch.int32), blank=0)
            except Exception as e:  # noqa
                out.write(json.dumps({"id": r["id"], "error": str(e)}) + "\n")
                continue
            spans = torchaudio.functional.merge_tokens(al[0], scores[0].exp())
            ratio = x.shape[1] / em.shape[1] / 16000.0
            res, si = [], 0
            for i in keep:
                n = len(roms[i])
                sp = spans[si: si + n]
                si += n
                res.append({"w": words[i], "s": round(sp[0].start * ratio, 3), "e": round(sp[-1].end * ratio, 3),
                            "score": round(sum(s.score * (s.end - s.start) for s in sp) / max(1, sum(s.end - s.start for s in sp)), 3)})
            out.write(json.dumps({"id": r["id"], "aligner": "torchaudio 2.8 MMS_FA + uroman", "words": res,
                                  "unaligned_words": [words[i] for i in range(len(words)) if not roms[i]]}, ensure_ascii=False) + "\n")
            out.flush()
            print(f"[{k + 1}/{len(refs)}] {r['id']} {len(res)} words", flush=True)


if __name__ == "__main__":
    main()
