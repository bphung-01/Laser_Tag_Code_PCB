"""
Vest top plate for the thin vest box (vest_box_thin.py), generated with CadQuery.

Run:   python vest_box_thin.py; python vest_top_plate_battery.py   (needs:  pip install cadquery)
Output: VestTopPlateBattery.step / .STL  (one solid; open the STEP in SolidWorks)

Battery: Anker Zolo 20,000 mAh (Amazon B0DSZKKJTK), listed as about
120 x 73.4 x 31.5 mm. Measure your pack with calipers and update BAT_* below.

In the thin box the pack lies flat on the floor of its bay, and its top is
level with the top of this plate. The plate has an opening over the bay and a
low lid over the pack (2 mm roof, 0.75 mm above the pack), open at the front so
the built-in cables come straight out. The box's bay walls and front lips stop
the pack sliding, the lid stops it lifting.

Second layer: the PTB_V2 protoboard (101.6 x 76.2 mm) screws onto four short
standoffs on the plate, over the board pocket, with its header edge toward +z
(the names end). The ribbon from the PCB below comes up through a strip of the
opening just past the header edge and folds over onto the header on top.

Peripherals, both screwed down from the top so they go on before the plate is
screwed to the vest:
  - the I2C 1602 LCD lies across the front of the lid (horizontal). Its I2C
    backpack hangs down through a notch in the plate into the space in front of
    the battery, so the LCD board sits just 2.5 mm above the lid.
  - the 8 ohm speaker sits on a pad on the lid, behind the LCD.

Coordinates match the thin vest box (VestThin.step, 203.2 x 165.1 mm):
  x  across the box (0 to 195.6), battery on the high-x side
  y  up
  z  along the box (0 to 165.1), cables point to -z
"""

import cadquery as cq
from vest_box_thin import (POST_TOP_Y, BODY_TOP_Y, Y_FLOOR as NEW_FLOOR_Y, BAY_X, BAY_Z, WALL as BAY_WALL,
                           W as BOX_X, L as BOX_Z, POST_HOLES)

# ---------------- vest box ----------------
POCKET_Z = (35.5, 129.0)   # board pocket in the box body, under the protoboard

# ---------------- plate ----------------
PLATE_T = 5.08
CORNER_R = 3.0
HOLE_D = 6.1               # same as the post holes in the vest box

# ---------------- protoboard on top (PTB_V2.kicad_pcb) ----------------
PTB_W, PTB_H = 101.6, 76.2         # KiCad x, KiCad y
PTB_HOLE_IN = 3.81                 # mounting holes, in from each edge (2.54 mm drill)
PTB_HDR_Y = (8.255, 36.195)        # 2x12 ribbon header along the board's left edge (KiCad y span)
PTB_CENTER = (60.0, None)          # plate (x, z) of the board centre; z None = centred on the pocket
BOSS_D = 5.0                       # standoffs
BOSS_H = 4.0
PILOT_D = 2.2                      # self-tapping M2.5 (or #2) screw, through boss and plate
RIBBON_W = 30.5                    # 24-conductor, 1.27 mm pitch, centred on the header
OPEN_INSET = 1.5                   # board edge resting on the plate, on each side
OPEN_RISE = 5.5                    # how far the opening reaches past the header edge
TAB = 8.0                          # square of plate kept under each board corner for its standoff
OPEN_R = 1.5                       # corner radius of the opening

# ---------------- battery ----------------
BAT_L = 120.0              # along z
BAT_W = 73.4               # across x
BAT_T = 31.5               # height
CLR = 0.75                 # above the pack, under the lid

# ---------------- lid over the battery ----------------
WALL = BAY_WALL            # lid walls sit on the plate right over the box's bay walls
ROOF = 2.0
LID_R = 1.5                # roundover on the lid's top edges

# ---------------- names (engraved on the underside, as on the old plate) ----------------
NAMES = "Ben Phung & Joaquin Gonzalez-Salgado"
NAMES_X = (40.2, 134.8)
NAMES_Z = (151.2, 155.5)
NAMES_DEPTH = 0.25
NAMES_FONT = "Arial"

# ---------------- peripherals ----------------
# I2C 1602 LCD (Handsontec DSP-1182): board 80 x 36, holes 75 x 31 apart, 2.5 mm
# in from the edges (the usual 1602 pattern; check yours). Lies across the lid,
# header (and I2C backpack) along its front edge, so the text reads with the top
# of the characters toward the cable end.
LCD_PCB = (80.0, 36.0)             # (x, z)
LCD_HOLE_IN = 2.5
LCD_Z0 = 0.5                       # front edge of the LCD board
LCD_GAP = 2.5                      # LCD board above the lid (chips on its back)
LCD_STANDOFF_D = 5.0
# I2C backpack on the back of the LCD, under the header: about 42 x 19.5 and
# 10.5 mm deep, from 6 to 48 mm along the LCD (front view, from the left).
BACKPACK_X = (6.0, 48.0)
BACKPACK_Z = 19.5
BACKPACK_DEPTH = 10.5
BACKPACK_CLR = 0.5
# DWEII 3 W 8 ohm mini speaker: body 31 x 28.2 x 15.3, one tab centred on each
# 28.2 mm end, 44 mm overall; holes about 37 mm apart (measure yours).
SPK_BODY = (31.0, 28.2)            # (x, z)
SPK_HOLES = [(18.5, 0.0), (-18.5, 0.0)]    # from the body centre, (x, z)
SPK_ZC = BOX_Z * 2 / 3             # speaker centre, about two thirds of the way back
SPK_PAD_H = 4.0                    # pad the speaker sits on, for screw thread
SPK_PAD_AROUND = 3.0               # pad reaches this far round each tab hole
PERIPH_PILOT_D = 2.2               # self-tapping M2.5
PERIPH_PILOT_DEPTH = 9.0

# ---------------------------------------------------------------------------
# Build frame: X = x, Y = -z, Z = y  (right-handed, Z up), rotated into the
# box frame at the end. Helpers take box-frame ranges.
Y_TOP = POST_TOP_Y + PLATE_T
bat_x0 = sum(BAY_X) / 2 - BAT_W / 2
bat = dict(x=(bat_x0, bat_x0 + BAT_W), y=(NEW_FLOOR_Y, NEW_FLOOR_Y + BAT_T),
           z=(BAY_Z[0] + 0.75, BAY_Z[0] + 0.75 + BAT_L))
assert bat["z"][1] <= BAY_Z[1], "battery longer than the bay"


def block(x, y, z):
    """Axis-aligned box from box-frame ranges, in the build frame."""
    return (cq.Workplane("XY")
            .box(x[1] - x[0], z[1] - z[0], y[1] - y[0], centered=False)
            .translate((x[0], -z[1], y[0])))


def cyl(x, z, d, y0, h):
    return cq.Workplane("XY").circle(d / 2).extrude(h).translate((x, -z, y0))


# lid: inner = the bay footprint, roof 0.75 mm above the pack, no front wall
ix, iz = BAY_X, BAY_Z
iy_top = bat["y"][1] + CLR
ox = (ix[0] - WALL, ix[1] + WALL)
oz = (iz[0], iz[1] + WALL)
oy_top = iy_top + ROOF
assert iy_top > Y_TOP - 0.01, "pack must not stick up past the lid"

plate = (cq.Workplane("XY").box(BOX_X, BOX_Z, PLATE_T, centered=False)
         .translate((0, -BOX_Z, POST_TOP_Y))
         .edges("|Z").fillet(CORNER_R))
lid = block(ox, (POST_TOP_Y, oy_top), oz).edges(">Z").fillet(LID_R)
part = plate.union(lid)
part = part.cut(block(ix, (POST_TOP_Y - 1, iy_top), (iz[0], iz[1])))   # opening + lid cavity

for hx, hz in POST_HOLES:
    part = part.cut(cyl(hx, hz, HOLE_D, POST_TOP_Y - 1, PLATE_T + 2))

# ---------------- protoboard ----------------
ptb_xc = PTB_CENTER[0]
ptb_zc = PTB_CENTER[1] if PTB_CENTER[1] is not None else sum(POCKET_Z) / 2
ptb_x0, ptb_z0 = ptb_xc - PTB_H / 2, ptb_zc - PTB_W / 2      # footprint corner: 76.2 in x, 101.6 in z


def ptb(kx, ky):
    """KiCad board coordinates (from the board's top-left corner) -> plate (x, z)."""
    return ptb_x0 + ky, ptb_z0 + PTB_W - kx


ptb_x = (ptb_x0, ptb_x0 + PTB_H)
ptb_z = (ptb_z0, ptb_z0 + PTB_W)
edge_z = ptb(0, 0)[1]                                         # header edge
assert ptb_x[0] > 3 and ptb_x[1] < ox[0] - 2, "protoboard hits the plate edge or the lid"
assert edge_z + OPEN_RISE < NAMES_Z[0] - 3, "opening runs into the names"
ptb_holes = [ptb(kx, ky) for kx in (PTB_HOLE_IN, PTB_W - PTB_HOLE_IN)
             for ky in (PTB_HOLE_IN, PTB_H - PTB_HOLE_IN)]

open_x = (ptb_x[0] + OPEN_INSET, ptb_x[1] - OPEN_INSET)
open_z = (ptb_z[0] + OPEN_INSET, edge_z + OPEN_RISE)
cutter = block(open_x, (POST_TOP_Y - 1, Y_TOP + 1), open_z)
for cx in ptb_x:
    for cz in ptb_z:
        tx = (cx, cx + TAB) if cx == ptb_x[0] else (cx - TAB, cx)
        tz = (cz, cz + TAB) if cz == ptb_z[0] else (cz - TAB, cz)
        cutter = cutter.cut(block(tx, (POST_TOP_Y - 2, Y_TOP + 2), tz))
try:
    cutter = cutter.edges("|Z").fillet(OPEN_R)
except Exception:
    pass
part = part.cut(cutter)

for hx, hz in ptb_holes:
    part = part.union(cyl(hx, hz, BOSS_D, Y_TOP - 1, BOSS_H + 1))
    part = part.cut(cyl(hx, hz, PILOT_D, POST_TOP_Y - 1, PLATE_T + BOSS_H + 2))

hdr_x = sorted(ptb(0, ky)[0] for ky in PTB_HDR_Y)
rib_xc = sum(hdr_x) / 2
ribbon_x = (rib_xc - RIBBON_W / 2, rib_xc + RIBBON_W / 2)
assert open_x[0] <= ribbon_x[0] and ribbon_x[1] <= open_x[1], "ribbon strip too narrow"

# ---------------- names ----------------
text_plane = cq.Plane(origin=(sum(NAMES_X) / 2, -sum(NAMES_Z) / 2, POST_TOP_Y),
                      xDir=(-1, 0, 0), normal=(0, 0, -1))
probe = cq.Workplane(text_plane).text(NAMES, 1.0, -NAMES_DEPTH, font=NAMES_FONT, halign="center", valign="center")
size = (NAMES_X[1] - NAMES_X[0]) / probe.val().BoundingBox().xlen
names = cq.Workplane(text_plane).text(NAMES, size, -NAMES_DEPTH, font=NAMES_FONT,
                                      halign="center", valign="center", combine=False)
part = part.cut(names)

# ---------------- LCD + speaker ----------------
lid_xc = sum(ix) / 2
lcd_x = (lid_xc - LCD_PCB[0] / 2, lid_xc + LCD_PCB[0] / 2)
lcd_z = (LCD_Z0, LCD_Z0 + LCD_PCB[1])
lcd_y0 = oy_top + LCD_GAP                                      # underside of the LCD board
lcd_holes = [(x, z) for x in (lcd_x[0] + LCD_HOLE_IN, lcd_x[1] - LCD_HOLE_IN)
             for z in (lcd_z[0] + LCD_HOLE_IN, lcd_z[1] - LCD_HOLE_IN)]
bp_x = (lcd_x[0] + BACKPACK_X[0] - BACKPACK_CLR, lcd_x[0] + BACKPACK_X[1] + BACKPACK_CLR)
bp_z = (lcd_z[0] - 1, min(lcd_z[0] + BACKPACK_Z + BACKPACK_CLR, iz[0]))
bp_bottom = lcd_y0 - BACKPACK_DEPTH
assert bp_z[1] <= bat["z"][0], "backpack would hit the battery"
assert bp_bottom > BODY_TOP_Y + 1, "backpack would hit the box"
spk_c = (lid_xc, SPK_ZC)
assert spk_c[1] - SPK_BODY[1] / 2 > lcd_z[1] + 2, "speaker overlaps the LCD"
spk_holes = [(spk_c[0] + dx, spk_c[1] + dz) for dx, dz in SPK_HOLES]
spk_y0 = oy_top + SPK_PAD_H
assert spk_c[1] + SPK_BODY[1] / 2 <= oz[1] - LID_R, "speaker runs off the back of the lid"

# notch in the plate (and lid) for the backpack to drop into, in front of the battery
part = part.cut(block(bp_x, (POST_TOP_Y - 1, oy_top + 1), bp_z))


def over_cavity(hx, hz, r):
    return ix[0] - r < hx < ix[1] + r and iz[0] - r < hz < iz[1] + r


def mounts():
    m = None
    depths = []
    jobs = []
    for hx, hz in lcd_holes:
        base = (oy_top - ROOF / 2) if over_cavity(hx, hz, LCD_STANDOFF_D / 2) else Y_TOP - 1
        boss = cyl(hx, hz, LCD_STANDOFF_D, base, lcd_y0 - base)
        m = boss if m is None else m.union(boss)
        jobs.append((hx, hz, lcd_y0))
    pad_x = (spk_c[0] + SPK_HOLES[1][0] - SPK_PAD_AROUND, spk_c[0] + SPK_HOLES[0][0] + SPK_PAD_AROUND)
    pad_z = (spk_c[1] - SPK_BODY[1] / 2 - 1, spk_c[1] + SPK_BODY[1] / 2 + 1)
    m = m.union(block(pad_x, (oy_top - ROOF / 2, spk_y0), pad_z).edges("|Z").fillet(2.0))
    jobs += [(hx, hz, spk_y0) for hx, hz in spk_holes]
    for hx, hz, top in jobs:
        # stop 0.6 mm above the battery if the hole is over it, else go through the plate
        floor = iy_top + 0.6 if over_cavity(hx, hz, PERIPH_PILOT_D / 2) else POST_TOP_Y - 1
        depth = min(PERIPH_PILOT_DEPTH, top - floor) if floor > POST_TOP_Y else top - floor
        m = m.cut(cyl(hx, hz, PERIPH_PILOT_D, top - depth, depth + 1))
        depths.append(round(min(depth, top - POST_TOP_Y), 1))
    return m, depths


periph, pilot_depths = mounts()
assert min(pilot_depths) >= 3.5, "screw holes too shallow"
part = part.union(periph)
part = part.cut(block(bp_x, (POST_TOP_Y - 1, oy_top + 1), bp_z))   # keep the notch clear of bosses

# build frame -> box frame (x, y up, z)
part = part.rotate((0, 0, 0), (1, 0, 0), -90)
periph = periph.rotate((0, 0, 0), (1, 0, 0), -90)

if __name__ == "__main__":
    import os
    here = os.path.dirname(os.path.abspath(__file__))
    cq.exporters.export(part, os.path.join(here, "VestTopPlateBattery.step"))
    cq.exporters.export(part, os.path.join(here, "VestTopPlateBattery.STL"), tolerance=0.05, angularTolerance=0.1)
    pack = block(bat["x"], bat["y"], bat["z"]).edges("|Y").fillet(6).rotate((0, 0, 0), (1, 0, 0), -90)
    cq.exporters.export(pack, os.path.join(here, "AnkerZolo20000_standin.step"))
    cq.exporters.export(pack, os.path.join(here, "AnkerZolo20000_standin.STL"))
    print("battery x %.1f-%.1f  y %.1f-%.1f  z %.1f-%.1f" % (*bat["x"], *bat["y"], *bat["z"]))
    print("plate y %.2f-%.2f, lid top y %.2f (%.2f above plate)" % (POST_TOP_Y, Y_TOP, oy_top, oy_top - Y_TOP))

    board_top = Y_TOP + BOSS_H + 1.6
    board = block(ptb_x, (Y_TOP + BOSS_H, board_top), ptb_z)
    for hx, hz in ptb_holes:
        board = board.cut(cyl(hx, hz, 2.54, Y_TOP + BOSS_H - 1, 4))
    hdr_z = sorted(ptb(kx, 0)[1] for kx in (1.9, 9.5))
    socket = block((ribbon_x[0] - 2.5, ribbon_x[1] + 2.5), (board_top, board_top + 9.0), hdr_z)
    rz = (edge_z + 1.5, edge_z + 2.5)
    ribbon = (block(ribbon_x, (BODY_TOP_Y, board_top + 9.0), rz)
              .union(block(ribbon_x, (board_top + 8.0, board_top + 9.0), (hdr_z[1], rz[1]))))
    extras = board.union(socket).rotate((0, 0, 0), (1, 0, 0), -90)
    cq.exporters.export(extras, os.path.join(here, "PTB_V2_standin.step"))
    cq.exporters.export(extras, os.path.join(here, "PTB_V2_standin.STL"))
    cq.exporters.export(ribbon.rotate((0, 0, 0), (1, 0, 0), -90), os.path.join(here, "Ribbon_standin.STL"))
    print("protoboard x %.1f-%.1f z %.1f-%.1f, board top y %.1f" % (*ptb_x, *ptb_z, board_top))

    cq.exporters.export(periph, os.path.join(here, "VestPeripheralMounts.step"))
    cq.exporters.export(periph, os.path.join(here, "VestPeripheralMounts.STL"))
    lcd = block(lcd_x, (lcd_y0, lcd_y0 + 1.6), lcd_z)
    lcd = lcd.union(block((lid_xc - 35.6, lid_xc + 35.6), (lcd_y0 + 1.6, lcd_y0 + 1.6 + 8.6),
                          (sum(lcd_z) / 2 - 12.1, sum(lcd_z) / 2 + 12.1)))           # display bezel
    lcd = lcd.union(block((bp_x[0] + 0.5, bp_x[1] - 0.5), (bp_bottom, lcd_y0),
                          (lcd_z[0] + 0.5, lcd_z[0] + BACKPACK_Z)))                 # I2C backpack
    for hx, hz in lcd_holes:
        lcd = lcd.cut(cyl(hx, hz, 3.0, lcd_y0 - 1, 3))
    spk = block((spk_c[0] - SPK_BODY[0] / 2, spk_c[0] + SPK_BODY[0] / 2), (spk_y0, spk_y0 + 15.3),
                (spk_c[1] - SPK_BODY[1] / 2, spk_c[1] + SPK_BODY[1] / 2))
    for hx, hz in spk_holes:
        tab_x = (spk_c[0] + SPK_BODY[0] / 2 - 1, hx + 3.5) if hx > spk_c[0] else (hx - 3.5, spk_c[0] - SPK_BODY[0] / 2 + 1)
        spk = spk.union(block(tab_x, (spk_y0, spk_y0 + 2.0), (hz - 4, hz + 4)).cut(cyl(hx, hz, 3.0, spk_y0 - 1, 4)))
    for name, s in [("LCD1602_standin", lcd), ("Speaker_standin", spk)]:
        s = s.rotate((0, 0, 0), (1, 0, 0), -90)
        cq.exporters.export(s, os.path.join(here, name + ".step"))
        cq.exporters.export(s, os.path.join(here, name + ".STL"))
    print("LCD board x %.1f-%.1f z %.1f-%.1f, underside y %.2f, glass top y %.2f; backpack x %.1f-%.1f down to y %.2f"
          % (*lcd_x, *lcd_z, lcd_y0, lcd_y0 + 10.2, *bp_x, bp_bottom))
    print("speaker centre (%.1f, %.1f), holes %s, top y %.2f; screw depths %s"
          % (*spk_c, [(round(a, 2), round(b, 2)) for a, b in spk_holes], spk_y0 + 15.3, pilot_depths))
