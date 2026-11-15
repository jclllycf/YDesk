"""Compare complete Studio reference/candidate frames without fitted alignment.

Requires the already installed numpy and Pillow. Values are decoded 8-bit sRGB
RGB differences; these are fidelity diagnostics, not perceptual similarity or
text-readability scores. Region masks use the reference geometry at pixel
centres, with its superellipse SDF and antialiasing width.

Single case:
  python -I tools/diagnostics/score_studio_reference.py --case reference/dock/case.json \
    --candidate candidate/dock/studio.png --baseline baseline/dock/studio.png \
    --output comparison/dock

Complete suite (each root contains <case-name>/studio.png):
  python -I tools/diagnostics/score_studio_reference.py --suite reference \
    --candidate-root candidate --baseline-root baseline --output comparison
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
from PIL import Image


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def read_rgb(path: Path) -> np.ndarray:
    with Image.open(path) as image:
        return np.asarray(image.convert("RGB"), dtype=np.int16)


def shape_sdf(px, py, width, height, radius, exponent):
    """Upstream roundedRectSDF in physical pixels (not exact Euclidean distance)."""
    dx, dy = np.abs(px) - width / 2, np.abs(py) - height / 2
    corner = (dx > -radius) & (dy > -radius)
    cx, cy = np.abs(px) - (width / 2 - radius), np.abs(py) - (height / 2 - radius)
    curved = (np.abs(cx) ** exponent + np.abs(cy) ** exponent) ** (1 / exponent) - radius
    straight = np.minimum(np.maximum(dx, dy), 0) + np.hypot(np.maximum(dx, 0), np.maximum(dy, 0))
    return np.where(corner, curved, straight), corner


def regions(spec: dict, image_shape):
    height, width = image_shape[:2]
    if list(spec["canvas"]) != [width, height]:
        raise ValueError(f"Case canvas {spec['canvas']} differs from frame {width}x{height}")
    x, y, w, h, radius = map(float, spec["rect"])
    k = float(spec["scale"])
    controls = spec["controls"]
    exponent = float(controls.get("shapeRoundness", 5))
    yy, xx = np.mgrid[:height, :width]
    px, py = xx + 0.5 - (x + w / 2), yy + 0.5 - (y + h / 2)
    sd, corner = shape_sdf(px, py, w, h, radius, exponent)
    aa = 0.001 * height
    thickness = float(controls.get("refThickness", 20)) * k
    shadow = controls.get("shadowPosition", {"x": 0, "y": -10})
    # Preset coordinates are Y-up. PNG rows are Y-down.
    shadow_sd, _ = shape_sdf(px - float(shadow["x"]) * k,
                             py + float(shadow["y"]) * k, w, h, radius, exponent)
    shadow_signal = np.exp(-np.abs(shadow_sd) / (float(controls.get("shadowExpand", 25)) * k))
    shadow_signal *= 0.6 * float(controls.get("shadowFactor", 15)) / 100
    glass = sd <= aa
    band = np.abs(sd) <= aa
    rim = (sd < -aa) & (sd > -thickness)
    shadow_mask = (sd > aa) & (shadow_signal >= 0.5 / 255)
    return {
        "full_frame": np.ones_like(sd, dtype=bool),
        "glass_and_visible_shadow": glass | shadow_mask,
        "glass_including_aa": glass,
        "interior_beyond_refraction": sd <= -max(thickness, aa),
        "refraction_rim": rim,
        "corner_rim": rim & corner,
        "straight_rim": rim & ~corner,
        "antialiasing_band": band,
        "exterior_shadow": shadow_mask,
        "outside_visible_effect": ~(glass | shadow_mask),
    }, {
        "pixel_centres": "(x + 0.5, y + 0.5); no translation, resizing or fitted registration",
        "antialias_half_width_px": aa,
        "refraction_width_px": thickness,
        "shadow_mask": "outside AA with theoretical subtractive shadow >= 0.5/255, including black backdrop",
        "sdf": "upstream superellipse approximation, physical pixels; independent of candidate pixels",
        "overlap": "diagnostic regions overlap; full frame includes large unaffected background",
    }


def score(error: np.ndarray, mask: np.ndarray):
    values = error[mask]
    if not values.size:
        return {"pixels": 0, "status": "empty region"}
    maximum = np.max(values, axis=1)
    return {
        "pixels": int(mask.sum()),
        "mae_rgb_255": float(values.mean()),
        "rmse_rgb_255": float(np.sqrt(np.square(values.astype(np.float64)).mean())),
        "max_channel_error_255": int(maximum.max()),
        "p95_max_channel_error_255": float(np.percentile(maximum, 95)),
        "p99_max_channel_error_255": float(np.percentile(maximum, 99)),
        "within_1_percent": float(100 * np.mean(maximum <= 1)),
        "within_4_percent": float(100 * np.mean(maximum <= 4)),
        "within_16_percent": float(100 * np.mean(maximum <= 16)),
    }


def heatmap(error, output):
    # Fixed scale: black=0; red increases up to 16; green increases 16..64;
    # blue increases 64..255. Compare different runs on the same colour scale.
    value = np.max(error, axis=2).astype(np.float64)
    rgb = np.stack((np.clip(value / 16, 0, 1), np.clip((value - 16) / 48, 0, 1),
                    np.clip((value - 64) / 191, 0, 1)), axis=2)
    Image.fromarray(np.rint(rgb * 255).astype(np.uint8)).save(output)


def compare(case_path: Path, candidate: Path, baseline: Path | None, output: Path):
    spec = json.loads(case_path.read_text(encoding="utf-8-sig"))
    reference = case_path.parent / "reference.png"
    background = case_path.parent / "background.png"
    ref, new = read_rgb(reference), read_rgb(candidate)
    if ref.shape != new.shape:
        raise ValueError(f"Frame sizes differ: reference {ref.shape}, candidate {new.shape}")
    masks, definitions = regions(spec, ref.shape)
    error = np.abs(new - ref)
    result = {
        "case": spec.get("name", case_path.parent.name),
        "measurement": "All decoded 8-bit sRGB RGB pixels; pass means max(abs(R,G,B)) <= threshold",
        "reference_commit": spec.get("referenceCommit"),
        "reference_renderer": spec.get("renderer"),
        "reference_version": spec.get("version"),
        "geometry": {key: spec[key] for key in ("canvas", "scale", "rect", "controls")},
        "region_definitions": definitions,
        "files": {"case": str(case_path.resolve()), "reference": str(reference.resolve()),
                  "background": str(background.resolve()), "candidate": str(candidate.resolve())},
        "sha256": {"case": digest(case_path), "reference": digest(reference),
                   "background": digest(background), "candidate": digest(candidate)},
        "candidate": {name: score(error, mask) for name, mask in masks.items()},
        "limitations": ["No perceptual similarity percentage is inferred from tolerance pass rates.",
                        "No human visual approval or text readability follows from material-only frames.",
                        "GLSL pow of negative values is backend-dependent; reference adapter disables dither.",
                        "Zero blur radius uses an identity kernel in the adapter (upstream helper is undefined there)."],
    }
    output.mkdir(parents=True, exist_ok=True)
    heatmap(error, output / "candidate-error.png")
    if baseline:
        old = read_rgb(baseline)
        if old.shape != ref.shape:
            raise ValueError(f"Baseline size {old.shape} differs from reference {ref.shape}")
        old_error = np.abs(old - ref)
        result["files"]["baseline"] = str(baseline.resolve())
        result["sha256"]["baseline"] = digest(baseline)
        result["baseline"] = {name: score(old_error, mask) for name, mask in masks.items()}
        result["delta"] = {}
        for name in masks:
            old_score, new_score = result["baseline"][name], result["candidate"][name]
            if not new_score["pixels"]:
                continue
            result["delta"][name] = {
                "mae_reduction_255": old_score["mae_rgb_255"] - new_score["mae_rgb_255"],
                "within_4_improvement_percentage_points": new_score["within_4_percent"] - old_score["within_4_percent"],
                "within_16_improvement_percentage_points": new_score["within_16_percent"] - old_score["within_16_percent"],
            }
        heatmap(old_error, output / "baseline-error.png")
    (output / "metrics.json").write_text(json.dumps(result, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    (output / "metrics.md").write_text(markdown([result]), encoding="utf-8")
    return result


def markdown(results):
    lines = ["# Studio full-frame fidelity diagnostics", "",
             "Errors are 8-bit sRGB channel differences at identical pixel coordinates. A tolerance pass rate is not a perceptual similarity score.", "",
             "| Case / region | Pixels | Old MAE | New MAE | Old <=4 | New <=4 | New <=16 | New max |",
             "|---|---:|---:|---:|---:|---:|---:|---:|"]
    for result in results:
        for name in ("full_frame", "glass_and_visible_shadow", "glass_including_aa", "interior_beyond_refraction",
                     "refraction_rim", "corner_rim", "straight_rim", "antialiasing_band", "exterior_shadow"):
            new = result["candidate"][name]
            if not new["pixels"]:
                lines.append(f"| {result['case']} / {name} | 0 | — | — | — | — | — | — |")
                continue
            old = result.get("baseline", {}).get(name, {})
            old_mae = f"{old['mae_rgb_255']:.4f}" if old else "—"
            old_pass = f"{old['within_4_percent']:.3f}%" if old else "—"
            lines.append(f"| {result['case']} / {name} | {new['pixels']} | {old_mae} | {new['mae_rgb_255']:.4f} | {old_pass} | {new['within_4_percent']:.3f}% | {new['within_16_percent']:.3f}% | {new['max_channel_error_255']} |")
    lines += ["", "Masks use the reference superellipse geometry, not the candidate image. Regions overlap. The full frame includes unchanged background; inspect the rim and AA results separately.",
              "", "Error heatmaps use a fixed scale: red rises from 0 to 16, green from 16 to 64, blue from 64 to 255. No resizing or alignment fitting was used.", ""]
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--case", type=Path)
    mode.add_argument("--suite", type=Path)
    parser.add_argument("--candidate", type=Path)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--candidate-root", type=Path)
    parser.add_argument("--baseline-root", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    if args.case:
        if not args.candidate:
            parser.error("--case requires --candidate")
        result = compare(args.case, args.candidate, args.baseline, args.output)
        print(json.dumps({"case": result["case"], "regions": result["candidate"], "output": str(args.output)}, indent=2))
        return
    if not args.candidate_root:
        parser.error("--suite requires --candidate-root")
    cases = sorted(args.suite.glob("*/case.json"))
    if not cases:
        parser.error("No */case.json files in suite")
    results = []
    for case in cases:
        name = case.parent.name
        candidate = args.candidate_root / name / "studio.png"
        baseline = args.baseline_root / name / "studio.png" if args.baseline_root else None
        results.append(compare(case, candidate, baseline, args.output / name))
    (args.output / "summary.json").write_text(json.dumps(results, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    (args.output / "summary.md").write_text(markdown(results), encoding="utf-8")
    print(json.dumps({"cases": [r["case"] for r in results], "output": str(args.output)}, indent=2))


if __name__ == "__main__":
    main()
