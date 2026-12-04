"""Director Studio planning (BB-DIR-003/004/006/008/009/010/012/013).

Deterministic: converts an approved Script + a LocationAssessment (from the
vision model, or user-entered) + the brand's equipment into a shooting plan.
Unknown attributes become questions/uncertainties, never facts.
"""
from __future__ import annotations

from .models import (BrandProfile, LocationAssessment, ObservationKind, Scene, Script, ShootingPlan,
                     Shot)
from .persian import estimate_speaking_seconds


def _obs(a: LocationAssessment, attr: str):
    return next((o for o in a.observations if o.attribute == attr), None)


def build_shooting_plan(profile: BrandProfile, script: Script, a: LocationAssessment,
                        words_per_minute: float = 130.0) -> ShootingPlan:
    cams = [e.item for e in profile.equipment if e.kind in ("camera", "phone")]
    mics = [e.item for e in profile.equipment if e.kind == "microphone"]
    lights = [e.item for e in profile.equipment if e.kind == "light"]
    supports = [e.item for e in profile.equipment if e.kind in ("tripod", "gimbal")]
    if not cams:
        raise ValueError("no camera or phone in equipment inventory; cannot plan shots")
    cam = cams[0]
    has_gimbal = any(e.kind == "gimbal" for e in profile.equipment)

    assumptions = [f"speaking pace {words_per_minute} wpm (estimate; calibrate with a test read)",
                   f"primary camera: {cam}"]
    uncertainties: list[str] = []
    window = _obs(a, "natural_light_source")
    if window and window.kind == ObservationKind.OBSERVED:
        lighting = f"Key from visible window ({window.evidence}); face the window at ~45°"
        if lights:
            lighting += f"; fill with {lights[0]} at low power"
        uncertainties.append("window light intensity and color change by hour; verify at shoot time")
    elif lights:
        lighting = f"Key with {lights[0]} at ~45°, diffused; no reliable natural source observed"
    else:
        lighting = "No light in inventory and no observed natural source: schedule daytime test shot"
        uncertainties.append("lighting adequacy unknown")
    for o in a.observations:
        if o.kind != ObservationKind.OBSERVED:
            uncertainties.append(f"{o.attribute}: {o.kind.value} ({o.evidence})")
    noise = _obs(a, "ambient_noise")
    audio = (f"{mics[0]} on talent" if mics else "phone mic at <50 cm; consider a lav mic")
    if noise is None or noise.kind != ObservationKind.OBSERVED:
        audio += "; record 10 s room tone and check noise on site (cannot be judged from images)"

    scenes: list[Scene] = []
    t = 0.0
    framings = {"hook": ("close", "push_in" if has_gimbal else "static"),
                "body": ("medium", "static"), "cta": ("close", "static")}
    for i, sec in enumerate(script.sections):
        dur = max(1.5, estimate_speaking_seconds(sec.text, words_per_minute))
        framing, move = framings[sec.kind]
        shots = [Shot(shot_id=f"S{i+1}A", framing=framing, angle="eye level, lens at eye height",
                      movement=move, camera=cam, audio=audio, lighting=lighting)]
        if sec.kind == "body":
            shots.append(Shot(shot_id=f"S{i+1}B", framing="insert", angle="45° top-down on hands/product",
                              movement="static", camera=cam, audio="room tone only (VO over B-roll)",
                              lighting=lighting, is_broll=True))
        scenes.append(Scene(scene_id=f"S{i+1}", purpose=sec.kind, dialogue=sec.text, start_s=round(t, 1),
                            duration_s=dur, location_id=a.location_id, shots=shots))
        t += dur

    checklist = [f"Charge/clear storage: {cam}", "Clean lens", "Airplane mode on filming phone"]
    checklist += [f"Test {m} levels" for m in mics] + [f"Set up {s}" for s in supports]
    checklist += [f"Ask/confirm: {q}" for q in a.questions_for_user]
    checklist += [f"Scene {s.scene_id} captured" for s in scenes]
    batch = [f"Group all '{s.shots[0].framing}' A-roll shots at {a.location_id} without moving lights"
             for s in scenes[:1]]
    batch.append("Shoot all inserts/B-roll for this and other scripts at the same table setup in one block")
    if any("multiple_angles" == o.attribute and o.kind == ObservationKind.OBSERVED for o in a.observations):
        batch.append("Location shows a second usable background; film a second video's A-roll after relighting")
    return ShootingPlan(content_id=script.content_id, location_id=a.location_id, scenes=scenes,
                        checklist=checklist, batch_opportunities=batch, assumptions=assumptions,
                        uncertainties=uncertainties, total_seconds=round(t, 1))
