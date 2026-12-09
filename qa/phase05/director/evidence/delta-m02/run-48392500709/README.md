# QA delta run 48392500709 (QA head b70c930) - preserved as run

- host: 42 PASS / 0 FAIL / 5 INFO (checks); bounded L001/L002 experiment 3 processes x 1200 renders (res.txt).
- core: refused GPU opens 5/5 PASS; bounded I013 experiment 3 processes (idle.txt).
- pm: 13 PASS / 1 FAIL. **Q03-06 FAIL is a QA test-design error, disclosed, not an engine finding**: the check flipped one
  byte in every installed .glb and expected the engine to report "placeholder". The engine excluded the failing files
  (bb3d_material.c `file_ok` -> `hash_mismatches++`, "missing/corrupt model: the procedural asset stays") and drew its
  built-in procedural stand-in, which the result message does not mention; the check therefore could not tell "tampered
  bytes used" from "tampered bytes refused". Replaced in checkpoint 2 by a decisive substitution check (a different valid
  model of the same pack copied over sofa_two_seat.glb; frames compared byte-for-byte), run 2. This file and pm.txt are kept
  unchanged as the failed evidence.
