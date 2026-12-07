# CUI patches BB-CUI-001/002 (vendored, PF-04)

| Patch | Source | SHA-256 |
|---|---|---|
| `0001-textarea-rtl-shaping.patch` (BB-CUI-001) | PR #4 `spikes/native_media/patches/cui/0001-textarea-rtl-shaping.patch` @ `0aa0039e59cdadd04ce89f8f8b50afe2a0cb2f7a` | `7a15afbedd93d46eaf3e626c96c26e25ffbb36c6650c047bd11c3c11e395d06e` |
| `0002-image-update-no-redraw-in-frame.patch` (BB-CUI-002) | same commit, `0002-image-update-no-redraw-in-frame.patch` | `53a8d5891410a51ea45e93be0efe58f2beaf82daa09186251601cf2183a97477` |

- Copied byte-for-byte (no adaptation). Base: CUI `0b8113f89134d5fc6771d4e97c1be76959261a81` (lock `BB_CUI_COMMIT`), MIT.
- Applied strictly: `git apply --check` then `git apply`, no `--ignore-whitespace`, no fuzz (PR #9 used
  `--ignore-whitespace`; PF-04 asks for strict application). Verified locally: both patches pass `--check` on the pin.
- `src/ui/CMakeLists.txt` verifies both SHA-256 values at configure time and that the checkout HEAD equals the pin.
- `.gitattributes` keeps the patches byte-exact (`-text`) on Windows checkouts.
