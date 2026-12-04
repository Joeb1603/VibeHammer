"""Measure a gdmissions layout image (scratch tool for M130-M132; not part of the repo).

Usage: python3 -I extract.py <image.png> <out.json> [overlay.png]
Writes the measured baseplates, walls, obstacles and objective icons in inches (x east from the west edge, y north
from the south edge, the battlefield 44" x 60" with north at the image's top), and an overlay drawing them over the
image for checking by eye.
"""
import json
import sys

import cv2
import numpy as np
from PIL import Image

W_IN, D_IN = 44.0, 60.0


def board_rect(im):
    dark = im.sum(axis=2) < 120
    rows = np.where(dark.sum(axis=1) > 0.55 * im.shape[1])[0]
    cols = np.where(dark.sum(axis=0) > 0.45 * im.shape[0])[0]
    # The border is a thick black line: its inner edges are the battlefield's edges.
    top = rows[rows < im.shape[0] / 2]
    bottom = rows[rows > im.shape[0] / 2]
    left = cols[cols < im.shape[1] / 2]
    right = cols[cols > im.shape[1] / 2]
    return int(top.max()) + 1, int(bottom.min()) - 1, int(left.max()) + 1, int(right.min()) - 1


class Frame:
    def __init__(self, y0, y1, x0, x1):
        self.y0, self.y1, self.x0, self.x1 = y0, y1, x0, x1
        self.sx = (x1 - x0 + 1) / W_IN
        self.sy = (y1 - y0 + 1) / D_IN

    def to_in(self, px, py):
        return ((px - self.x0 + 0.5) / self.sx, D_IN - (py - self.y0 + 0.5) / self.sy)

    def to_px(self, x, y):
        return (x * self.sx + self.x0 - 0.5, (D_IN - y) * self.sy + self.y0 - 0.5)


def masks(im):
    r, g, b = (im[:, :, k].astype(int) for k in range(3))
    s = r + g + b
    base = (s > 630) & (r - g >= 5) & (r - g <= 12) & (g - b >= 4) & (g - b <= 12)
    green = (g - r > 30) & (g - b > 12) & (s < 400)
    orange = (r - g > 45) & (g - b > 70)
    white = (r > 240) & (g > 240) & (b > 240)
    dark = s < 150
    return base, green, orange, white, dark


def rect_of(points, frame):
    rect = cv2.minAreaRect(points.astype(np.float32))
    box = cv2.boxPoints(rect)
    return [list(map(lambda v: round(float(v), 2), frame.to_in(px, py))) for px, py in box], rect


def components(mask, min_area):
    n, lab, stats, _ = cv2.connectedComponentsWithStats(mask.astype(np.uint8), connectivity=8)
    out = []
    for i in range(1, n):
        if stats[i, cv2.CC_STAT_AREA] >= min_area:
            out.append(lab == i)
    return out


def arms(comp, angle_deg):
    """Split a rectilinear component (in a frame turned by angle_deg) into straight runs: rectangles in pixels."""
    h, w = comp.shape
    c = (w / 2, h / 2)
    m = cv2.getRotationMatrix2D(c, angle_deg, 1.0)
    rot = cv2.warpAffine(comp.astype(np.uint8) * 255, m, (w, h), flags=cv2.INTER_NEAREST)
    inv = cv2.invertAffineTransform(m)
    out = []
    for kernel in (np.ones((1, 31), np.uint8), np.ones((31, 1), np.uint8)):
        run = cv2.morphologyEx(rot, cv2.MORPH_OPEN, kernel)
        n, lab, stats, _ = cv2.connectedComponentsWithStats(run, connectivity=8)
        for i in range(1, n):
            if stats[i, cv2.CC_STAT_AREA] < 60:
                continue
            x, y, ww, hh = (stats[i, k] for k in range(4))
            pts = np.array([[x, y], [x + ww, y], [x + ww, y + hh], [x, y + hh]], np.float64)
            back = np.hstack([pts, np.ones((4, 1))]) @ inv.T
            out.append(back)
    return out


def main():
    path, out_path = sys.argv[1], sys.argv[2]
    overlay_path = sys.argv[3] if len(sys.argv) > 3 else None
    im = np.asarray(Image.open(path).convert("RGB"))
    y0, y1, x0, x1 = board_rect(im)
    frame = Frame(y0, y1, x0, x1)
    board = np.zeros(im.shape[:2], bool)
    board[y0:y1 + 1, x0:x1 + 1] = True
    base, green, orange, white, dark = masks(im)
    base &= board
    green &= board
    orange &= board
    # Baseplates: the regions inside a black outline that hold the grey hatching (the fill is translucent over the
    # board, so its colour changes with the zone under it).
    r_, g_, b_ = (im[:, :, k].astype(int) for k in range(3))
    s_ = r_ + g_ + b_
    platefill = (s_ > 640) & (r_ - g_ >= 3) & (r_ - g_ <= 12) & (g_ - b_ >= 4) & (g_ - b_ <= 14) & board
    hatch = (np.abs(r_ - g_) < 10) & (np.abs(g_ - b_) < 12) & (r_ > 110) & (r_ < 190) & board
    outline = (s_ < 200) & board
    # The plate: its hatching closed (the hatching is on the plates only), then cut along the black outlines so two
    # plates side by side stay two.
    h8 = hatch.astype(np.uint8)
    body = cv2.morphologyEx(h8, cv2.MORPH_CLOSE, np.ones((31, 31), np.uint8))
    body = cv2.morphologyEx(body, cv2.MORPH_OPEN, np.ones((9, 9), np.uint8)).astype(bool) & ~outline
    n, lab, stats, _ = cv2.connectedComponentsWithStats(body.astype(np.uint8), connectivity=4)
    pieces = []
    for i in range(1, n):
        area = stats[i, cv2.CC_STAT_AREA]
        if area < 1500:
            continue
        comp = lab == i
        if hatch[comp].mean() < 0.05:
            continue
        cnts, _ = cv2.findContours(comp.astype(np.uint8), cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
        filled = np.zeros(comp.shape, np.uint8)
        cv2.drawContours(filled, cnts, -1, 1, -1)
        pieces.append(filled)

    def fill_ratio(mask):
        cnts, _ = cv2.findContours(mask, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
        pts = np.vstack([c.reshape(-1, 2) for c in cnts])
        rect = cv2.minAreaRect(pts.astype(np.float32))
        return float(mask.sum()) / max(1.0, float(rect[1][0] * rect[1][1]))

    # Pieces split by a measurement line (as thick as an outline) are merged back when the two make one rectangle.
    merged = True
    while merged:
        merged = False
        grown = [cv2.dilate(pc, np.ones((15, 15), np.uint8)) for pc in pieces]
        for a in range(len(pieces)):
            for b in range(a + 1, len(pieces)):
                if not (grown[a] & pieces[b]).any():
                    continue
                union = cv2.morphologyEx(pieces[a] | pieces[b], cv2.MORPH_CLOSE, np.ones((15, 15), np.uint8))
                if fill_ratio(union) >= 0.86:
                    pieces[a] = union
                    del pieces[b]
                    merged = True
                    break
            if merged:
                break
    plates = []
    for filled in pieces:
        filled = cv2.dilate(filled, np.ones((5, 5), np.uint8))
        cnts, _ = cv2.findContours(filled, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
        pts = max(cnts, key=cv2.contourArea).reshape(-1, 2)
        poly, rect = rect_of(pts, frame)
        plates.append({"polygon_in": poly, "angle": round(float(rect[2]), 1),
                       "size_in": [round(float(rect[1][0]) / frame.sx, 2), round(float(rect[1][1]) / frame.sy, 2)],
                       "fill": round(float(cv2.contourArea(pts)) / max(1.0, float(rect[1][0] * rect[1][1])), 3)})
    walls = []
    for name, mask in (("wall", green), ("obstacle", orange)):
        grown = cv2.dilate(mask.astype(np.uint8), np.ones((3, 3), np.uint8))
        for comp in components(grown, 80):
            ys, xs = np.where(comp)
            pts = np.stack([xs, ys], axis=1)
            _, rect = rect_of(pts, frame)
            for arm in arms(comp, rect[2]):
                walls.append({"kind": name,
                              "polygon_in": [list(map(lambda v: round(float(v), 2), frame.to_in(px, py))) for px, py in arm]})
    objectives = []
    for comp in components(white & board, 400):
        ys, xs = np.where(comp)
        if xs.max() - xs.min() < 30 or ys.max() - ys.min() < 30:
            continue
        cx, cy = xs.mean(), ys.mean()
        objectives.append({"centre_in": [round(float(v), 2) for v in frame.to_in(cx, cy)]})
    data = {"image": path, "board_px": [int(x0), int(y0), int(x1), int(y1)], "px_per_in": [round(frame.sx, 3), round(frame.sy, 3)],
            "plates": plates, "features": walls, "objectives": objectives}
    with open(out_path, "w") as f:
        json.dump(data, f, indent=1)
    if overlay_path:
        ov = im.copy()
        for p in plates:
            pts = np.array([frame.to_px(*v) for v in p["polygon_in"]], np.int32)
            cv2.polylines(ov, [pts], True, (255, 0, 255), 3)
        for w in walls:
            pts = np.array([frame.to_px(*v) for v in w["polygon_in"]], np.int32)
            cv2.polylines(ov, [pts], True, (0, 0, 255) if w["kind"] == "wall" else (255, 0, 0), 2)
        for o in objectives:
            cx, cy = frame.to_px(*o["centre_in"])
            cv2.circle(ov, (int(cx), int(cy)), 8, (0, 200, 0), -1)
        Image.fromarray(ov).save(overlay_path)
    print(f"{path}: {len(plates)} plates, {len(walls)} features, {len(objectives)} objectives, "
          f"px/in {frame.sx:.3f} x {frame.sy:.3f}")


if __name__ == "__main__":
    main()
