"""
Thin vest box, built from scratch with CadQuery from clean dimensions.

Run:   python vest_box_thin.py      (needs:  pip install cadquery)
Output: VestThin.step / .STL, in the same coordinates as Vest.SLDPRT

Every feature of the old box (Vest-1.STL) is redrawn from exact numbers so
neighbouring layers share edges exactly (no sliver faces, so SolidWorks imports
one solid). Changes from the old box:
  - the solid block under the PCB (old y 7.62 to 26.92) is cut to a 2 mm
    floor, so everything above it is 17.3 mm lower (box 36.04 tall, was 53.34);
  - the box is 203.2 mm wide (8 in, was 195.6) so the battery bay sits well
    clear of the PCB: its inner wall is ~9 mm past the PCB recess;
  - the battery lies flat on the floor of its bay, walls up to the plate round
    its sides and back, low lips at the front corners, front open for cables.

Layers (y, mm):
  0     - 3.81   bottom plate: chamfered octagon, big round hole, rounded edge
  3.81  - 7.62   strap channels (X pattern between triangular pads)
  7.62  - 9.62   floor
  9.62  - 12.16  PCB pocket (for leads under the board) with bosses at its holes
  12.16 - 15.72  PCB recess (the board sits on the pocket rim)
  15.72 - 36.04  corner posts; battery bay walls
x runs across the box (PCB on the low-x side), z along it (0 to 165.1), and
the battery's cables point to -z.
"""

import os
import cadquery as cq

HERE = os.path.dirname(os.path.abspath(__file__))

# ---------------- overall ----------------
W = 203.2                    # across (x)
L = 165.1                    # along (z)
CX, CZ = W / 2, L / 2
CORNER_R = 5.0               # rounded vertical corners of the body and posts

Y_PLATE = 3.81               # bottom plate top
Y_STRAP = 7.62               # strap channel top
FLOOR = 2.0
Y_FLOOR = Y_STRAP + FLOOR    # 9.62
DROP = 26.92 - Y_FLOOR       # 17.3: how much lower than the old box everything above is
Y_POCKET = 29.46 - DROP      # 12.16: PCB pocket rim
BODY_TOP_Y = 33.02 - DROP    # 15.72
POST_TOP_Y = 53.34 - DROP    # 36.04 = underside of the plate

# ---------------- bottom plate ----------------
OCT_CHAMFER = 31.8           # 45 deg corner cuts of the bottom plate
BIG_HOLE_D = 103.9
BOTTOM_ROUND = 3.0           # rounded bottom edge

# ---------------- strap channels (pads between the channels) ----------------
SIDE_PAD_Z = 31.8            # side pads start this far from each end
SIDE_PAD_DEPTH = 46.1        # and reach this far in from the side
PAD_TIP = 4.75               # half-width of the flat tips
END_PAD_HALF = 35.1          # end pad (centre) half-width at the end
END_PAD_DEPTH = 30.8         # end pad reaches this far in from the end
SMALL_PAD = (36.1, 66.0)     # small end pads span this far from the centre line
SMALL_PAD_DEPTH = 15.45

# ---------------- holes ----------------
POST = 19.05                 # corner post size
POST_HOLE_D = 6.1
POST_HOLE_IN = 9.55
POST_HOLES = [(POST_HOLE_IN, POST_HOLE_IN), (W - POST_HOLE_IN, POST_HOLE_IN),
              (POST_HOLE_IN, L - POST_HOLE_IN), (W - POST_HOLE_IN, L - POST_HOLE_IN)]
PCB_HOLE_D = 4.07            # through holes for the PCB's screws
PCB_HOLES = [(x, z) for x in (11.455, 108.864) for z in (34.566, 129.816)]

# ---------------- PCB ----------------
PCB_RECESS = ((6.38, 113.94), (29.49, 134.90))      # board outline + clearance (x, z)
PCB_POCKET = ((11.455, 108.864), (35.06, 129.32))   # under the board, for its leads
PCB_BOSS_R = 5.1                                    # material left round each screw hole

# ---------------- battery bay (Anker Zolo 20,000 mAh, ~120 x 73.4 x 31.5) ----------------
BAY_W = 74.55
BAY_RIGHT_WALL = 3.0
BAY_X = (W - BAY_RIGHT_WALL - BAY_W, W - BAY_RIGHT_WALL)
BAY_Z = (20.25, 141.75)
WALL = 2.5
LIP = 6.0                    # front corner lips stop the pack sliding out
LIP_TOP_Y = Y_FLOOR + 20.0   # low, so the LCD's I2C backpack can hang above them
assert BAY_X[0] - WALL > PCB_RECESS[0][1] + 5, "battery bay too close to the PCB"
assert BAY_Z[1] + WALL < L - POST, "bay runs into the back posts"

# Build frame: X = x, Y = -z, Z = y (Z up); rotated into the box frame at the end.


def block(x, y, z):
    return (cq.Workplane("XY").box(x[1] - x[0], z[1] - z[0], y[1] - y[0], centered=False)
            .translate((x[0], -z[1], y[0])))


def prism(pts, y0, y1):
    return (cq.Workplane("XY").workplane(offset=y0)
            .polyline([(x, -z) for x, z in pts]).close().extrude(y1 - y0))


def cyl(x, z, d, y0, y1):
    return cq.Workplane("XY").workplane(offset=y0).center(x, -z).circle(d / 2).extrude(y1 - y0)


def body(y0, y1):
    return block((0, W), (y0, y1), (0, L)).edges("|Z").fillet(CORNER_R)


def mirror_x(pts):
    return [(W - x, z) for x, z in reversed(pts)]


def mirror_z(pts):
    return [(x, L - z) for x, z in reversed(pts)]


def build():
    # bottom plate
    c = OCT_CHAMFER
    v = prism([(c, 0), (W - c, 0), (W, c), (W, L - c), (W - c, L), (c, L), (0, L - c), (0, c)], 0, Y_PLATE)
    v = v.faces("<Z").edges().fillet(BOTTOM_ROUND)
    v = v.cut(cyl(CX, CZ, BIG_HOLE_D, -1, Y_PLATE + 1))

    # strap channel pads
    side = [(0, SIDE_PAD_Z), (SIDE_PAD_DEPTH, CZ - PAD_TIP), (SIDE_PAD_DEPTH, CZ + PAD_TIP), (0, L - SIDE_PAD_Z)]
    end = [(CX - END_PAD_HALF, 0), (CX + END_PAD_HALF, 0), (CX + PAD_TIP, END_PAD_DEPTH), (CX - PAD_TIP, END_PAD_DEPTH)]
    a, b = SMALL_PAD
    small = [(CX - b, 0), (CX - a, 0), (CX - (a + b) / 2, SMALL_PAD_DEPTH)]
    small_r = [(CX + a, 0), (CX + b, 0), (CX + (a + b) / 2, SMALL_PAD_DEPTH)]
    for pts in (side, mirror_x(side), end, mirror_z(end), small, small_r, mirror_z(small), mirror_z(small_r)):
        v = v.union(prism(pts, Y_PLATE, Y_STRAP))

    # floor, pocket level, recess level
    v = v.union(body(Y_STRAP, Y_POCKET))
    pocket = block(PCB_POCKET[0], (Y_FLOOR, Y_POCKET + 1), PCB_POCKET[1])
    for hx, hz in PCB_HOLES:
        pocket = pocket.cut(cyl(hx, hz, 2 * PCB_BOSS_R, Y_FLOOR - 1, Y_POCKET + 2))
    v = v.cut(pocket)
    v = v.union(body(Y_POCKET, BODY_TOP_Y))
    v = v.cut(block(PCB_RECESS[0], (Y_POCKET, BODY_TOP_Y + 1), PCB_RECESS[1]))

    # corner posts
    for px in ((0, POST), (W - POST, W)):
        for pz in ((0, POST), (L - POST, L)):
            post = block(px, (BODY_TOP_Y, POST_TOP_Y), pz)
            outer = post.edges("|Z").edges(cq.selectors.NearestToPointSelector(
                (0 if px[0] == 0 else W, 0 if pz[0] == 0 else -L, (BODY_TOP_Y + POST_TOP_Y) / 2)))
            v = v.union(outer.fillet(CORNER_R))

    # battery bay down to the floor, open at the front for the cables
    v = v.cut(block(BAY_X, (Y_FLOOR, POST_TOP_Y + 1), BAY_Z))
    v = v.cut(block((BAY_X[0] + LIP, min(BAY_X[1] - LIP, W - POST - 0.5)), (Y_FLOOR, POST_TOP_Y + 1),
                    (-1, BAY_Z[0])))
    wy = (BODY_TOP_Y, POST_TOP_Y)
    v = v.union(block((BAY_X[0] - WALL, BAY_X[0]), wy, (BAY_Z[0], BAY_Z[1] + WALL)))
    v = v.union(block((BAY_X[1], W), wy, (BAY_Z[0], BAY_Z[1] + WALL)))
    v = v.union(block((BAY_X[0] - WALL, W), wy, (BAY_Z[1], BAY_Z[1] + WALL)))
    for lx in ((BAY_X[0], BAY_X[0] + LIP), (BAY_X[1] - LIP, BAY_X[1])):
        v = v.union(block(lx, (Y_FLOOR, LIP_TOP_Y), (BAY_Z[0] - WALL, BAY_Z[0])))

    # holes through everything
    for hx, hz in POST_HOLES:
        v = v.cut(cyl(hx, hz, POST_HOLE_D, Y_STRAP, POST_TOP_Y + 1))
    for hx, hz in PCB_HOLES:
        v = v.cut(cyl(hx, hz, PCB_HOLE_D, -1, Y_POCKET + 1))
    v = v.clean()
    return v.rotate((0, 0, 0), (1, 0, 0), -90)


if __name__ == "__main__":
    v = build()
    s = v.val()
    bb = s.BoundingBox()
    E = sorted(e.Length() for e in s.Edges())
    print("valid %s, %d solid(s), %d faces, shortest edge %.3f mm" % (s.isValid(), len(s.Solids()), len(s.Faces()), E[0]))
    print("box x %.2f-%.2f  y %.2f-%.2f  z %.2f-%.2f" % (bb.xmin, bb.xmax, bb.ymin, bb.ymax, bb.zmin, bb.zmax))
    print("battery bay x %.2f-%.2f (inner wall %.1f mm past the PCB recess)" % (*BAY_X, BAY_X[0] - WALL - PCB_RECESS[0][1]))
    cq.exporters.export(v, os.path.join(HERE, "VestThin.step"))
    cq.exporters.export(v, os.path.join(HERE, "VestThin.STL"), tolerance=0.05, angularTolerance=0.1)
