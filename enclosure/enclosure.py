# OBD logger enclosure: ESP32-S3-Zero + SN65HVD230. Units: mm. Usage:
#   blender -b --python enclosure.py
import bpy, bmesh, os, math

OUT = os.path.dirname(os.path.abspath(__file__))
# ---------------- PARAMETERS (adjust to your measured parts) ----------------
WALL, FLOOR, LID_T = 2.0, 2.0, 2.0
IX, IY, IZ = 46.0, 52.0, 16.0          # inside dimensions
CORNER_R = 3.0                          # outer corner radius
ESP_W, ESP_L, ESP_T = 18.0, 23.5, 1.2  # Waveshare ESP32-S3-Zero
ESP_CX = -8.0                           # ESP centre X (left side)
CLR = 0.3                               # guide clearance
LEDGE_H = 1.5                           # ESP ledge height above the floor
USB_W, USB_H = 12.0, 7.0                # USB-C opening (fits the cable's plastic shell)
CAN_W, CAN_L, CAN_HT = 10.5, 35.1, 12.0   # measured SN65HVD230 (width, total length, height incl. terminal block)
CAN_CX = 10.5
CAN_GAP_BACK = 4.0                      # gap between terminal block and back wall to bend the wires
NOTCH_W, NOTCH_D = 8.0, 9.0             # cable exit (back wall, 4 x 26 AWG wires)
TAB_H = 6.0                             # lid tab: leaves ~3 mm for the wire bundle
POST_R, PILOT_R = 2.75, 0.9             # posts for M2 self-tapping screws
LID_HOLE_R, CB_R, CB_D = 1.2, 2.3, 1.0  # M2 clearance + counterbore in the lid
SKIN = 0.6                              # thin lid skin over the LED

H = FLOOR + IZ
CAN_CY = -IY / 2 + CAN_GAP_BACK + CAN_L / 2
OX, OY = IX + 2 * WALL, IY + 2 * WALL
PX, PY = IX / 2 - POST_R + 0.5, IY / 2 - POST_R + 0.5   # posts sunk 0.5 into the walls (avoids tangent faces)
E = 0.01

bpy.ops.wm.read_factory_settings(use_empty=True)

def box(name, x0, x1, y0, y1, z0, z1):
    bpy.ops.mesh.primitive_cube_add(size=1, location=((x0+x1)/2, (y0+y1)/2, (z0+z1)/2))
    o = bpy.context.object; o.name = name; o.scale = (x1-x0, y1-y0, z1-z0)
    bpy.ops.object.transform_apply(scale=True); return o

def cyl(name, x, y, z0, z1, r, axis='Z', seg=48):
    bpy.ops.mesh.primitive_cylinder_add(vertices=seg, radius=r, depth=z1-z0, location=(x, y, (z0+z1)/2))
    o = bpy.context.object; o.name = name; return o

def cyl_y(name, x, z, y0, y1, r, seg=48):
    bpy.ops.mesh.primitive_cylinder_add(vertices=seg, radius=r, depth=y1-y0, location=(x, (y0+y1)/2, z),
                                        rotation=(math.pi/2, 0, 0))
    o = bpy.context.object; o.name = name; return o

def boolean(target, cutter, op):
    m = target.modifiers.new("b", 'BOOLEAN'); m.operation = op; m.object = cutter
    try: m.solver = 'EXACT'
    except Exception: pass
    bpy.context.view_layer.objects.active = target
    bpy.ops.object.modifier_apply(modifier=m.name)
    bpy.data.objects.remove(cutter, do_unlink=True)

def rounded(name, sx, sy, z0, z1, r):
    o = box(name, -sx/2 + r, sx/2 - r, -sy/2, sy/2, z0, z1)
    boolean(o, box("t", -sx/2, sx/2, -sy/2 + r, sy/2 - r, z0, z1), 'UNION')
    for x in (-1, 1):
        for y in (-1, 1):
            boolean(o, cyl("c", x*(sx/2 - r), y*(sy/2 - r), z0, z1, r), 'UNION')
    return o

# ---------------- BASE ----------------
base = rounded("base", OX, OY, 0, H, CORNER_R)
boolean(base, box("hueco", -IX/2, IX/2, -IY/2, IY/2, FLOOR, H + 1), 'DIFFERENCE')
# corner posts
for x in (-PX, PX):
    for y in (-PY, PY):
        boolean(base, cyl("p", x, y, FLOOR - E, H, POST_R), 'UNION')
        boolean(base, cyl("h", x, y, FLOOR + 2, H + 1, PILOT_R, seg=24), 'DIFFERENCE')
# ESP guides: ledges + side walls + rear stop
ey1 = IY/2; ey0 = ey1 - ESP_L
ex0, ex1 = ESP_CX - ESP_W/2, ESP_CX + ESP_W/2
gy0 = ey0 + 2
for side in (-1, 1):
    edge = ex0 if side < 0 else ex1
    # ledge under the board edge (1.5 mm inwards)
    lx0, lx1 = (edge, edge + 1.5) if side < 0 else (edge - 1.5, edge)
    boolean(base, box("rep", lx0, lx1, gy0, ey1 + E, FLOOR - E, FLOOR + LEDGE_H), 'UNION')
    # outer guide wall
    gx0, gx1 = (edge - CLR - 1.2, edge - CLR) if side < 0 else (edge + CLR, edge + CLR + 1.2)
    boolean(base, box("gui", gx0, gx1, gy0, ey1 + E, FLOOR - E, FLOOR + LEDGE_H + ESP_T + 1.0), 'UNION')
# rear stop (centred and narrow to clear solder joints on the edges)
boolean(base, box("tope", ESP_CX - 2, ESP_CX + 2, ey0 - CLR - 1.5, ey0 - CLR, FLOOR - E, FLOOR + LEDGE_H + ESP_T + 1.0), 'UNION')
# USB-C opening (stadium) in the front wall
usb_z = FLOOR + LEDGE_H + ESP_T + 1.6
r = USB_H / 2
boolean(base, box("usb", ESP_CX - USB_W/2 + r, ESP_CX + USB_W/2 - r, IY/2 - E, OY/2 + 1, usb_z - r, usb_z + r), 'DIFFERENCE')
for s in (-1, 1):
    boolean(base, cyl_y("usbc", ESP_CX + s*(USB_W/2 - r), usb_z, IY/2 - E, OY/2 + 1, r), 'DIFFERENCE')
# cable exit: U notch from the top of the back wall
boolean(base, box("notch", CAN_CX - NOTCH_W/2, CAN_CX + NOTCH_W/2, -OY/2 - 1, -IY/2 + E, H - NOTCH_D + NOTCH_W/2, H + 1), 'DIFFERENCE')
boolean(base, cyl_y("notchr", CAN_CX, H - NOTCH_D + NOTCH_W/2, -OY/2 - 1, -IY/2 + E, NOTCH_W/2), 'DIFFERENCE')
# CAN module side rails (middle section, clear of terminal block and pins)
for side in (-1, 1):
    edge = CAN_CX + side * CAN_W / 2
    gx0, gx1 = (edge - CLR - 1.2, edge - CLR) if side < 0 else (edge + CLR, edge + CLR + 1.2)
    boolean(base, box("cang", gx0, gx1, CAN_CY - 8, CAN_CY + 8, FLOOR - E, FLOOR + 3.0), 'UNION')
# zip-tie slots in the floor (cable strain relief)
for s in (-1, 1):
    boolean(base, box("zip", CAN_CX + s*4.5 - 0.9, CAN_CX + s*4.5 + 0.9, -IY/2 + 0.4, -IY/2 + CAN_GAP_BACK - 0.6, -1, FLOOR + 1), 'DIFFERENCE')

# ---------------- LID (in assembled position, z = H..H+LID_T) ----------------
lid = rounded("lid", OX, OY, H, H + LID_T, CORNER_R)
for x in (-PX, PX):
    for y in (-PY, PY):
        boolean(lid, cyl("lh", x, y, H - 1, H + LID_T + 1, LID_HOLE_R, seg=24), 'DIFFERENCE')
        boolean(lid, cyl("cb", x, y, H + LID_T - CB_D, H + LID_T + 1, CB_R, seg=32), 'DIFFERENCE')
# tab that drops into the notch and leaves a window for the wires
tab_w = NOTCH_W - 2 * 0.3
boolean(lid, box("tab", CAN_CX - tab_w/2, CAN_CX + tab_w/2, -OY/2, -IY/2 - 0.3, H - TAB_H, H + E), 'UNION')
# thin area over the ESP so the LED shows through the plastic
boolean(lid, box("led", ex0 + 1, ex1 - 1, gy0 + 1, IY/2 - 4, H - 1, H + LID_T - SKIN), 'DIFFERENCE')

# ---------------- validation ----------------
def check(o):
    bm = bmesh.new(); bm.from_mesh(o.data)
    nm = sum(1 for e in bm.edges if not e.is_manifold)
    d = o.dimensions; bm.free()
    print(f"[{o.name}] {d.x:.1f} x {d.y:.1f} x {d.z:.1f} mm  non-manifold edges={nm}")
check(base); check(lid)

def export(o, path):
    for ob in bpy.context.scene.objects: ob.select_set(False)
    o.select_set(True); bpy.context.view_layer.objects.active = o
    bpy.ops.wm.stl_export(filepath=path, export_selected_objects=True, ascii_format=False)
    print("STL:", path)

export(base, os.path.join(OUT, "enclosure_base.stl"))
# lid: export flipped (top face on the print bed)
lid.rotation_euler = (math.pi, 0, 0); bpy.context.view_layer.objects.active = lid
lid.select_set(True); bpy.ops.object.transform_apply(rotation=True)
export(lid, os.path.join(OUT, "enclosure_lid.stl"))
lid.rotation_euler = (math.pi, 0, 0); bpy.ops.object.transform_apply(rotation=True)

# ---------------- preview render ----------------
if os.environ.get("RENDER", "1") == "1":
    lid.location.z = 22
    def mat(n, c, a=1.0):
        m = bpy.data.materials.new(n); m.use_nodes = True
        b = m.node_tree.nodes["Principled BSDF"]; b.inputs["Base Color"].default_value = (*c, 1)
        b.inputs["Alpha"].default_value = a
        return m
    base.data.materials.append(mat("pla", (0.85, 0.85, 0.82)))
    lid.data.materials.append(mat("pla2", (0.85, 0.85, 0.82)))
    esp = box("ESP_ref", ex0, ex1, ey0, ey1, FLOOR + LEDGE_H, FLOOR + LEDGE_H + ESP_T)
    esp.data.materials.append(mat("pcb", (0.05, 0.15, 0.6)))
    usbr = box("USB_ref", ESP_CX - 4.5, ESP_CX + 4.5, ey1 - 7.3, ey1 + 0.2, FLOOR + LEDGE_H + ESP_T, FLOOR + LEDGE_H + ESP_T + 3.2)
    usbr.data.materials.append(mat("metal", (0.7, 0.7, 0.72)))
    can = box("CAN_ref", CAN_CX - CAN_W/2, CAN_CX + CAN_W/2, CAN_CY - CAN_L/2, CAN_CY + CAN_L/2, FLOOR, FLOOR + 1.6)
    can.data.materials.append(mat("pcb2", (0.05, 0.3, 0.6)))
    term = box("TERM_ref", CAN_CX - 5, CAN_CX + 5, CAN_CY - CAN_L/2, CAN_CY - CAN_L/2 + 7.5, FLOOR + 1.6, FLOOR + CAN_HT)
    term.data.materials.append(mat("blue", (0.1, 0.3, 0.9)))
    sc = bpy.context.scene
    sc.render.engine = 'CYCLES'; sc.cycles.device = 'CPU'; sc.cycles.samples = 24
    sc.render.resolution_x, sc.render.resolution_y = 1100, 800
    world = bpy.data.worlds.new("w"); sc.world = world; world.use_nodes = True
    world.node_tree.nodes["Background"].inputs[0].default_value = (0.9, 0.92, 0.95, 1)
    world.node_tree.nodes["Background"].inputs[1].default_value = 0.6
    bpy.ops.object.light_add(type='SUN', rotation=(0.6, 0.3, 0.8)); bpy.context.object.data.energy = 3.5
    for name, loc, path in [("front_usb_view", (70, 95, 75), "preview.png"),
                            ("rear_cable_view", (-60, -100, 70), "preview_rear.png")]:
        bpy.ops.object.camera_add(location=loc); cam = bpy.context.object
        cons = cam.constraints.new('TRACK_TO')
        tgt = bpy.data.objects.get("tgt") or bpy.data.objects.new("tgt", None)
        if tgt.name not in sc.collection.objects: sc.collection.objects.link(tgt)
        tgt.location = (0, 0, 14); cons.target = tgt; cons.track_axis = 'TRACK_NEGATIVE_Z'; cons.up_axis = 'UP_Y'
        cam.data.lens = 50; sc.camera = cam
        sc.render.filepath = os.path.join(OUT, path)
        bpy.ops.render.render(write_still=True)
        print("PNG:", sc.render.filepath)
