"""Builds the Workshop level of the Ashlar demo: its meshes, materials and the map itself.

Everything in /Game/Workshop and /Game/Maps/Workshop is made by this script (no sample or
marketplace content). Run it with the editor's Python commandlet:

    UnrealEditor-Cmd.exe AshlarDemo.uproject -run=pythonscript -script="<path>/build_workshop.py"

It is idempotent: assets are recreated and the map is rebuilt from scratch each run.
"""
import math
import os
import random
import sys

import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import workshop_meshes as wm  # noqa: E402

ROOT = "/Game/Workshop"
MESHES = ROOT + "/Meshes"
MATERIALS = ROOT + "/Materials"
MAP = "/Game/Maps/Workshop"

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary


def log(message):
    unreal.log("[workshop] " + message)


def fresh(path):
    if eal.does_asset_exist(path):
        eal.delete_asset(path)


# ------------------------------------------------------------------------------------------
# Meshes
# ------------------------------------------------------------------------------------------

def make_mesh(name, data, collision=True):
    path = MESHES + "/" + name
    fresh(path)
    mesh = unreal.DynamicMesh()
    buffers = unreal.GeometryScriptSimpleMeshBuffers()
    buffers.vertices = [unreal.Vector(*v) for v in data.vertices]
    buffers.normals = [unreal.Vector(*n) for n in data.normals]
    buffers.uv0 = [unreal.Vector2D(*uv) for uv in data.uvs]
    buffers.triangles = [unreal.IntVector(*t) for t in data.triangles]
    unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(mesh, buffers, 0)
    options = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    options.enable_recompute_normals = False
    options.enable_recompute_tangents = True
    options.enable_nanite = False
    options.enable_collision = collision
    result = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(mesh, path, options)
    static_mesh = result[0] if isinstance(result, (tuple, list)) else result
    if static_mesh is None:
        raise RuntimeError("could not create " + path)
    eal.save_asset(path)
    log("mesh %s: %d vertices, %d triangles" % (name, len(data.vertices), len(data.triangles)))
    return static_mesh


def build_meshes():
    m = {}
    m["floor"] = make_mesh("SM_Floor", wm.rounded_box(3000, 3000, 20, 0.0, 1).translated(0, 0, -10))
    m["slab"] = make_mesh("SM_WallSlab", wm.rounded_box(100, 100, 100, 0.0, 1))
    m["block"] = make_mesh("SM_AshlarBlock", wm.rounded_box(30, 89.2, 45.9, 0.9, 3))
    m["bench_top"] = make_mesh("SM_BenchTop", wm.rounded_box(66, 480, 6, 0.8, 3))
    m["bench_leg"] = make_mesh("SM_BenchLeg", wm.rounded_box(58, 6, 72, 0.6, 3))
    m["light_bar"] = make_mesh("SM_LightBar", wm.rounded_box(4, 300, 2.4, 0.6, 3), collision=False)
    m["strip"] = make_mesh("SM_Strip", wm.rounded_box(1.6, 100, 1.2, 0.4, 2), collision=False)
    m["cable"] = make_mesh("SM_Cable", wm.rounded_cylinder(0.18, 100, 0.05, 12, 1), collision=False)
    m["book_a"] = make_mesh("SM_BookA", wm.rounded_box(24, 32, 3, 0.5, 2))
    m["book_b"] = make_mesh("SM_BookB", wm.rounded_box(20, 27, 2.4, 0.5, 2))
    m["stone"] = make_mesh("SM_Stone", wm.rounded_box(9, 15, 7, 0.6, 3))
    m["vessel"] = make_mesh("SM_Vessel", wm.vessel(8.0, 24.0, 0.7, 1.2))
    m["sphere"] = make_mesh("SM_Sphere", wm.sphere(8.5))
    m["ring"] = make_mesh("SM_Ring", wm.ring(17.0, 16.2, 0.12), collision=False)
    m["window"] = make_mesh("SM_WindowPane", wm.plane(100, 100), collision=False)
    return m


# ------------------------------------------------------------------------------------------
# Materials
# ------------------------------------------------------------------------------------------

def new_material(name):
    path = MATERIALS + "/" + name
    fresh(path)
    return asset_tools.create_asset(name, MATERIALS, unreal.Material, unreal.MaterialFactoryNew())


def expr(material, cls, x, y, **props):
    node = mel.create_material_expression(material, cls, x, y)
    for key, value in props.items():
        node.set_editor_property(key, value)
    return node


def scalar(material, name, value, x, y):
    return expr(material, unreal.MaterialExpressionScalarParameter, x, y, parameter_name=name, default_value=value)


def vector(material, name, color, x, y):
    return expr(material, unreal.MaterialExpressionVectorParameter, x, y, parameter_name=name, default_value=unreal.LinearColor(*color))


def custom(material, code, inputs, output_type, x, y, description="Custom"):
    node = expr(material, unreal.MaterialExpressionCustom, x, y, code=code, output_type=output_type, description=description)
    pins = []
    for name in inputs:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        pins.append(pin)
    node.set_editor_property("inputs", pins)
    return node


def finish(material):
    mel.layout_material_expressions(material)
    mel.recompile_material(material)
    eal.save_asset(material.get_path_name())
    return material


def material_studio():
    """Lit surfaces: a base colour with a slow world-space variation of tone and roughness."""
    m = new_material("M_Studio")
    base = vector(m, "BaseColor", (0.05, 0.045, 0.04, 1), -900, -200)
    rough = scalar(m, "Roughness", 0.6, -900, 0)
    metal = scalar(m, "Metallic", 0.0, -900, 100)
    spec = scalar(m, "Specular", 0.5, -900, 200)
    amount = scalar(m, "Variation", 0.12, -900, 300)
    scale = scalar(m, "VariationScale", 180.0, -900, 400)
    world = expr(m, unreal.MaterialExpressionWorldPosition, -900, 600)
    code = (
        "float3 p = World / max(Scale, 1.0);\n"
        "float n = sin(p.x * 1.7 + sin(p.y * 2.3 + p.z * 0.7)) * 0.5 + sin(p.y * 3.1 - p.z * 1.3 + sin(p.x * 0.9)) * 0.3 "
        "+ sin((p.x + p.y + p.z) * 5.3) * 0.2;\n"
        "float v = 1.0 + n * Amount;\n"
        "return float4(Base * v, saturate(Rough * (1.0 + n * Amount * 0.8)));"
    )
    node = custom(m, code, ["World", "Scale", "Amount", "Base", "Rough"], unreal.CustomMaterialOutputType.CMOT_FLOAT4, -500, 0, "Variation")
    for src, pin in ((world, "World"), (scale, "Scale"), (amount, "Amount"), (rough, "Rough")):
        mel.connect_material_expressions(src, "", node, pin)
    mel.connect_material_expressions(base, "RGB", node, "Base")
    rgb = expr(m, unreal.MaterialExpressionComponentMask, -250, -100, r=True, g=True, b=True, a=False)
    alpha = expr(m, unreal.MaterialExpressionComponentMask, -250, 100, r=False, g=False, b=False, a=True)
    mel.connect_material_expressions(node, "", rgb, "")
    mel.connect_material_expressions(node, "", alpha, "")
    mel.connect_material_property(rgb, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(alpha, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(metal, "", unreal.MaterialProperty.MP_METALLIC)
    mel.connect_material_property(spec, "", unreal.MaterialProperty.MP_SPECULAR)
    return finish(m)


def material_emissive():
    """Light strips, the marker: an unlit colour times an intensity (Glow for fading)."""
    m = new_material("M_Emissive")
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    color = vector(m, "Color", (1.0, 0.8, 0.6, 1), -600, 0)
    intensity = scalar(m, "Intensity", 10.0, -600, 150)
    glow = scalar(m, "Glow", 1.0, -600, 250)
    mul1 = expr(m, unreal.MaterialExpressionMultiply, -350, 50)
    mul2 = expr(m, unreal.MaterialExpressionMultiply, -200, 50)
    mel.connect_material_expressions(color, "RGB", mul1, "A")
    mel.connect_material_expressions(intensity, "", mul1, "B")
    mel.connect_material_expressions(mul1, "", mul2, "A")
    mel.connect_material_expressions(glow, "", mul2, "B")
    mel.connect_material_property(mul2, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    return finish(m)


def material_sky():
    """The dusk outside the window: a vertical gradient in world height."""
    m = new_material("M_DuskSky")
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    world = expr(m, unreal.MaterialExpressionWorldPosition, -800, 0)
    low = vector(m, "Horizon", (0.55, 0.42, 0.40, 1), -800, 120)
    high = vector(m, "Zenith", (0.06, 0.10, 0.22, 1), -800, 240)
    intensity = scalar(m, "Intensity", 60.0, -800, 360)
    code = "float t = saturate((World.z - 40.0) / 520.0);\nt = t * t * (3.0 - 2.0 * t);\nreturn lerp(Low, High, t) * Intensity;"
    node = custom(m, code, ["World", "Low", "High", "Intensity"], unreal.CustomMaterialOutputType.CMOT_FLOAT3, -450, 0, "Dusk")
    mel.connect_material_expressions(world, "", node, "World")
    mel.connect_material_expressions(low, "RGB", node, "Low")
    mel.connect_material_expressions(high, "RGB", node, "High")
    mel.connect_material_expressions(intensity, "", node, "Intensity")
    mel.connect_material_property(node, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    return finish(m)


def material_screen():
    """The stage screen: the widget's pixels as light on dark glass, with a hairline edge."""
    m = new_material("M_StageScreen")
    m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("translucency_pass", unreal.MaterialTranslucencyPass.MTP_BEFORE_DOF)
    try:
        m.set_editor_property("output_translucent_velocity", True)
    except Exception:  # older property name
        pass
    white = unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture")
    tex = expr(m, unreal.MaterialExpressionTextureSampleParameter2D, -900, 0, parameter_name="SlateUI", texture=white)
    uv = expr(m, unreal.MaterialExpressionTextureCoordinate, -900, 250)
    power = scalar(m, "Power", 1.0, -900, 350)
    bright = scalar(m, "Brightness", 110.0, -900, 450)
    glass = vector(m, "Glass", (0.012, 0.012, 0.014, 1), -900, 550)
    glass_opacity = scalar(m, "GlassOpacity", 0.78, -900, 650)
    edge = vector(m, "EdgeColor", (0.9, 0.92, 1.0, 1), -900, 750)
    edge_width = scalar(m, "EdgeWidth", 0.0016, -900, 850)
    aspect = scalar(m, "Aspect", 1280.0 / 960.0, -900, 950)
    code = (
        "float2 d = min(UV, 1.0 - UV);\n"
        "float e = min(d.x * Aspect, d.y);\n"
        "float rim = 1.0 - smoothstep(EdgeWidth * 0.4, EdgeWidth, e);\n"
        "float a = saturate(Ui.a);\n"
        "float3 light = Ui.rgb * Bright * Power;\n"
        "float3 col = lerp(Glass, light, a) + Edge * rim * 0.3 * Bright * Power;\n"
        "float op = saturate(max(a * (0.55 + 0.4 * Power), GlassOp * Power) + rim * 0.5);\n"
        "return float4(col, op);"
    )
    node = custom(m, code, ["Ui", "UV", "Power", "Bright", "Glass", "GlassOp", "Edge", "EdgeWidth", "Aspect"],
                  unreal.CustomMaterialOutputType.CMOT_FLOAT4, -450, 300, "Screen")
    mel.connect_material_expressions(tex, "RGBA", node, "Ui")
    mel.connect_material_expressions(uv, "", node, "UV")
    mel.connect_material_expressions(power, "", node, "Power")
    mel.connect_material_expressions(bright, "", node, "Bright")
    mel.connect_material_expressions(glass, "RGB", node, "Glass")
    mel.connect_material_expressions(glass_opacity, "", node, "GlassOp")
    mel.connect_material_expressions(edge, "RGB", node, "Edge")
    mel.connect_material_expressions(edge_width, "", node, "EdgeWidth")
    mel.connect_material_expressions(aspect, "", node, "Aspect")
    rgb = expr(m, unreal.MaterialExpressionComponentMask, -200, 250, r=True, g=True, b=True, a=False)
    alpha = expr(m, unreal.MaterialExpressionComponentMask, -200, 400, r=False, g=False, b=False, a=True)
    mel.connect_material_expressions(node, "", rgb, "")
    mel.connect_material_expressions(node, "", alpha, "")
    mel.connect_material_property(rgb, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.connect_material_property(alpha, "", unreal.MaterialProperty.MP_OPACITY)
    return finish(m)


def instance(name, parent, scalars=None, vectors=None):
    path = MATERIALS + "/" + name
    fresh(path)
    mi = asset_tools.create_asset(name, MATERIALS, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, parent)
    for key, value in (scalars or {}).items():
        mel.set_material_instance_scalar_parameter_value(mi, key, value)
    for key, value in (vectors or {}).items():
        mel.set_material_instance_vector_parameter_value(mi, key, unreal.LinearColor(*value))
    eal.save_asset(path)
    return mi


def build_materials():
    studio = material_studio()
    emissive = material_emissive()
    mats = {
        "screen": material_screen(),
        "sky": material_sky(),
        # Near-black with a warm undertone; the floor is polished enough to carry soft reflections.
        "floor": instance("MI_Floor", studio, {"Roughness": 0.34, "Variation": 0.18, "VariationScale": 260.0, "Specular": 0.5},
                          {"BaseColor": (0.020, 0.0175, 0.015, 1)}),
        "stone": instance("MI_Stone", studio, {"Roughness": 0.68, "Variation": 0.10, "VariationScale": 70.0},
                          {"BaseColor": (0.050, 0.044, 0.038, 1)}),
        "stones": [instance("MI_Stone_%d" % i, studio, {"Roughness": 0.62 + 0.04 * i, "Variation": 0.10, "VariationScale": 60.0 + 9 * i},
                            {"BaseColor": tuple(c * (0.84 + 0.1 * i) for c in (0.040, 0.035, 0.030)) + (1,)}) for i in range(4)],
        "wall": instance("MI_Wall", studio, {"Roughness": 0.82, "Variation": 0.08, "VariationScale": 300.0},
                         {"BaseColor": (0.028, 0.025, 0.022, 1)}),
        "ceiling": instance("MI_Ceiling", studio, {"Roughness": 0.9, "Variation": 0.0},
                            {"BaseColor": (0.012, 0.011, 0.010, 1)}),
        "bench": instance("MI_Bench", studio, {"Roughness": 0.42, "Variation": 0.22, "VariationScale": 24.0, "Specular": 0.45},
                          {"BaseColor": (0.032, 0.022, 0.016, 1)}),
        "metal": instance("MI_DarkMetal", studio, {"Roughness": 0.3, "Metallic": 1.0, "Variation": 0.04},
                          {"BaseColor": (0.20, 0.17, 0.14, 1)}),
        "ceramic": instance("MI_Ceramic", studio, {"Roughness": 0.5, "Variation": 0.03, "VariationScale": 8.0},
                            {"BaseColor": (0.15, 0.14, 0.13, 1)}),
        "paper": instance("MI_BookGrey", studio, {"Roughness": 0.85, "Variation": 0.05},
                          {"BaseColor": (0.11, 0.10, 0.092, 1)}),
        "ink": instance("MI_BookBlack", studio, {"Roughness": 0.7, "Variation": 0.05},
                        {"BaseColor": (0.018, 0.017, 0.016, 1)}),
        "fixture": instance("MI_Fixture", studio, {"Roughness": 0.4, "Metallic": 1.0, "Variation": 0.0},
                            {"BaseColor": (0.03, 0.028, 0.026, 1)}),
        "strip_warm": instance("MI_StripWarm", emissive, {"Intensity": 180.0}, {"Color": (1.0, 0.78, 0.55, 1)}),
        "strip_cool": instance("MI_StripCool", emissive, {"Intensity": 90.0}, {"Color": (0.75, 0.82, 1.0, 1)}),
        "marker": instance("MI_Marker", emissive, {"Intensity": 36.0}, {"Color": (1.0, 0.56, 0.22, 1)}),
    }
    return mats


# ------------------------------------------------------------------------------------------
# The map
# ------------------------------------------------------------------------------------------

def load_class(path):
    cls = unreal.load_class(None, path)
    if cls is None:
        raise RuntimeError("missing class " + path)
    return cls


def spawn(cls, location, rotation=(0, 0, 0), label=None, folder=None):
    actor = actors.spawn_actor_from_class(cls, unreal.Vector(*location), unreal.Rotator(*rotation))
    if label:
        actor.set_actor_label(label)
    if folder:
        actor.set_folder_path(folder)
    return actor


def rotator(pitch, yaw, roll=0.0):
    # unreal.Rotator(roll, pitch, yaw)
    return (roll, pitch, yaw)


def mesh_actor(mesh, material, location, rotation=(0, 0, 0), scale=(1, 1, 1), label=None, folder="Workshop", shadows=True):
    actor = spawn(unreal.StaticMeshActor, location, rotation, label, folder)
    component = actor.get_editor_property("static_mesh_component")
    component.set_static_mesh(mesh)
    component.set_material(0, material)
    component.set_mobility(unreal.ComponentMobility.STATIC)
    actor.set_actor_scale3d(unreal.Vector(*scale))
    component.set_editor_property("cast_shadow", shadows)
    # Lit by every light, the lantern's included (the lantern itself is on channel 1 only).
    component.set_editor_property("lighting_channels", unreal.LightingChannels(channel0=True, channel1=True, channel2=False))
    return actor


def light_channels(component, own_light=False):
    component.set_editor_property("lighting_channels", unreal.LightingChannels(channel0=True, channel1=not own_light, channel2=False))


def rect_light(location, rotation, width, height, lumens, color, label, barn=88.0, shadows=True, volumetric=0.6, radius=1600.0):
    actor = spawn(unreal.RectLight, location, rotation, label, "Lights")
    light = actor.get_editor_property("rect_light_component")
    light.set_mobility(unreal.ComponentMobility.MOVABLE)
    light.set_editor_property("intensity_units", unreal.LightUnits.LUMENS)
    light.set_editor_property("intensity", lumens)
    light.set_editor_property("light_color", unreal.Color(r=color[0], g=color[1], b=color[2], a=255))
    light.set_editor_property("source_width", width)
    light.set_editor_property("source_height", height)
    light.set_editor_property("barn_door_angle", barn)
    light.set_editor_property("barn_door_length", 8.0 if barn < 88 else 0.0)
    light.set_editor_property("attenuation_radius", radius)
    light.set_editor_property("cast_shadows", shadows)
    light.set_editor_property("volumetric_scattering_intensity", volumetric)
    light_channels(light)
    return actor


def build_map(meshes, mats):
    fresh(MAP)
    unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
    random.seed(7)

    # Room ------------------------------------------------------------------------------
    BACK = 760.0      # back wall face (x)
    LEFT = -560.0     # left wall face (y)
    RIGHT = 640.0     # right wall face (y)
    HEIGHT = 560.0
    mesh_actor(meshes["floor"], mats["floor"], (0, 0, 0), label="Floor")
    mesh_actor(meshes["slab"], mats["ceiling"], (100, 40, HEIGHT + 10), scale=(30, 30, 0.2), label="Ceiling")
    # The left wall has a tall slit window: four slabs around the opening.
    win_x, win_w, win_low, win_high = 120.0, 46.0, 40.0, 500.0
    def wall_box(x0, x1, z0, z1, label):
        mesh_actor(meshes["slab"], mats["wall"], ((x0 + x1) / 2, LEFT - 15, (z0 + z1) / 2), scale=((x1 - x0) / 100, 0.3, (z1 - z0) / 100), label=label)
    wall_box(-1400, win_x - win_w / 2, -10, HEIGHT + 10, "Wall_Left_A")
    wall_box(win_x + win_w / 2, 1600, -10, HEIGHT + 10, "Wall_Left_B")
    wall_box(win_x - win_w / 2, win_x + win_w / 2, -10, win_low, "Wall_Left_Sill")
    wall_box(win_x - win_w / 2, win_x + win_w / 2, win_high, HEIGHT + 10, "Wall_Left_Head")
    mesh_actor(meshes["slab"], mats["wall"], (100, RIGHT + 15, HEIGHT / 2), scale=(30, 0.3, HEIGHT / 100 + 0.2), label="Wall_Right")
    mesh_actor(meshes["slab"], mats["wall"], (-900, 40, HEIGHT / 2), scale=(0.3, 30, HEIGHT / 100 + 0.2), label="Wall_Front")
    mesh_actor(meshes["slab"], mats["wall"], (BACK + 45, 40, HEIGHT / 2), scale=(0.3, 30, HEIGHT / 100 + 0.2), label="Wall_Back_Core")

    # The ashlar wall: dressed stone blocks in running bond, each set a hair differently.
    course, unit = 46.7, 90.0
    rows = int(HEIGHT // course) + 1
    count = 0
    for row in range(rows):
        offset = (unit / 2.0) if row % 2 else 0.0
        y = LEFT - unit + offset
        while y < RIGHT + unit:
            depth = random.uniform(-0.35, 0.35)
            stone = random.choice(mats["stones"])
            mesh_actor(meshes["block"], stone, (BACK + 15 + depth, y + unit / 2.0, row * course + course / 2.0), label="Ashlar_%02d" % count, folder="AshlarWall")
            count += 1
            y += unit
    log("ashlar wall: %d blocks" % count)

    # The dusk behind the slit window.
    mesh_actor(meshes["window"], mats["sky"], (win_x, LEFT - 160, 280), rotator(-90, 90), scale=(8, 8, 1), label="Dusk", folder="Window", shadows=False)

    # Bench -------------------------------------------------------------------------------
    bench_x, bench_top = 560.0, 78.0
    mesh_actor(meshes["bench_top"], mats["bench"], (bench_x, 0, bench_top - 3), label="Bench_Top", folder="Bench")
    for y in (-205.0, 205.0):
        mesh_actor(meshes["bench_leg"], mats["bench"], (bench_x, y, 36), label="Bench_Leg", folder="Bench")

    # A few precise objects on the right half of the bench.
    mesh_actor(meshes["book_a"], mats["paper"], (bench_x + 4, 120, bench_top + 1.5), (0, 0, 8), label="Book_A", folder="Bench")
    mesh_actor(meshes["book_b"], mats["ink"], (bench_x + 2, 122, bench_top + 4.2), (0, 0, -4), label="Book_B", folder="Bench")
    mesh_actor(meshes["stone"], mats["stone"], (bench_x - 6, 160, bench_top + 3.5), (0, 0, 22), label="Ashlar_Block", folder="Bench")
    mesh_actor(meshes["vessel"], mats["ceramic"], (bench_x + 10, 62, bench_top), label="Vessel", folder="Bench")
    mesh_actor(meshes["sphere"], mats["metal"], (bench_x - 12, 88, bench_top), label="Sphere", folder="Bench")

    # Where generated props land: a fine amber ring inlaid in the bench, left of centre.
    spot_cls = load_class("/Script/AshlarDemo.AshlarPlacementSpot")
    spot = spawn(spot_cls, (bench_x - 4, -150, bench_top + 0.02), label="PlacementSpot", folder="Bench")
    spot.get_editor_property("marker").set_static_mesh(meshes["ring"])
    spot.get_editor_property("marker").set_material(0, mats["marker"])
    spot.set_editor_property("target_height", 46.0)
    spot.set_editor_property("model_yaw", 28.0)

    # The stage screen floats behind the bench, facing the room.
    screen_cls = load_class("/Script/AshlarDemo.AshlarStageScreen")
    screen = spawn(screen_cls, (bench_x + 70, -20, 246), rotator(0, 180), label="StageScreen", folder="Stage")
    screen.set_editor_property("screen_material", mats["screen"])
    screen.set_editor_property("world_width", 300.0)

    # Lights ------------------------------------------------------------------------------
    # Key: a large softbox above and in front of the bench, its pool falling off into the dark.
    rect_light((300, -260, 430), (0, -47, 38), 260, 140, 9000.0, (255, 236, 214, 255), "Key_Softbox", barn=55.0, volumetric=0.3, radius=2200.0)

    # Wall washers: grazing light down the stone from a ceiling slot and up from a floor slot.
    mesh_actor(meshes["strip"], mats["strip_warm"], (BACK - 34, 40, 0.6), scale=(1.5, 12.0, 1.0), label="Wash_Floor_Strip", folder="Lights", shadows=False)
    rect_light((BACK - 34, 40, 2), rotator(72, 0), 1180, 3, 5000.0, (255, 196, 140, 255), "Wash_Floor", barn=40.0, volumetric=0.15)
    mesh_actor(meshes["strip"], mats["strip_warm"], (BACK - 70, 40, HEIGHT - 0.6), scale=(1.5, 12.0, 1.0), label="Wash_Ceiling_Strip", folder="Lights", shadows=False)
    rect_light((BACK - 70, 40, HEIGHT - 2), rotator(-68, 0), 1180, 3, 5500.0, (255, 214, 172, 255), "Wash_Ceiling", barn=40.0, volumetric=0.1)

    # Ceiling lines: two long, thin strips running toward the stone wall.
    for y in (-330.0, 380.0):
        mesh_actor(meshes["strip"], mats["strip_cool"], (100, y, HEIGHT - 0.6), (0, 0, 90), scale=(1.0, 14.0, 1.0), label="Ceiling_Line", folder="Lights", shadows=False)

    # Dusk through the slit window: cool, soft, carried by the fog.
    rect_light((win_x, LEFT - 40, 260), rotator(-14, 90), 46, 380, 2400.0, (150, 175, 255, 255), "Window_Light", barn=40.0, volumetric=0.5, radius=2600.0)

    # A low, cool fill from behind the camera so the darks keep their shape.
    rect_light((-820, 40, 280), rotator(-8, 0), 900, 300, 600.0, (170, 185, 255, 255), "Fill", barn=88.0, shadows=False, volumetric=0.0, radius=3000.0)

    # Atmosphere -------------------------------------------------------------------------
    fog_actor = spawn(unreal.ExponentialHeightFog, (0, 0, 0), label="Fog", folder="Atmosphere")
    fog = fog_actor.get_editor_property("component")
    fog.set_editor_property("fog_density", 0.004)
    fog.set_editor_property("fog_height_falloff", 0.4)
    fog.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.002, 0.002, 0.0025, 1))
    fog.set_editor_property("enable_volumetric_fog", True)
    fog.set_editor_property("volumetric_fog_scattering_distribution", 0.55)
    fog.set_editor_property("volumetric_fog_albedo", unreal.Color(r=200, g=196, b=190, a=255))
    fog.set_editor_property("volumetric_fog_extinction_scale", 1.0)
    fog.set_editor_property("volumetric_fog_distance", 2400.0)

    ppv = spawn(unreal.PostProcessVolume, (0, 0, 200), label="Grade", folder="Atmosphere")
    ppv.set_editor_property("unbound", True)
    s = ppv.get_editor_property("settings")
    def setp(name, value):
        s.set_editor_property("override_" + name, True)
        s.set_editor_property(name, value)
    setp("auto_exposure_method", unreal.AutoExposureMethod.AEM_MANUAL)
    setp("auto_exposure_apply_physical_camera_exposure", False)
    setp("auto_exposure_bias", -5.5)
    setp("bloom_intensity", 0.6)
    setp("bloom_threshold", -1.0)
    setp("vignette_intensity", 0.38)
    setp("film_grain_intensity", 0.06)
    setp("color_saturation", unreal.Vector4(1.0, 1.0, 1.0, 0.94))
    setp("color_contrast", unreal.Vector4(1.0, 1.0, 1.0, 1.06))
    setp("color_gain_shadows", unreal.Vector4(1.02, 1.0, 0.97, 1.0))
    setp("lumen_scene_lighting_quality", 2.0)
    setp("lumen_scene_detail", 1.5)
    setp("lumen_final_gather_quality", 2.0)
    setp("lumen_reflection_quality", 1.5)
    setp("lumen_max_trace_distance", 3000.0)
    setp("dynamic_global_illumination_method", unreal.DynamicGlobalIlluminationMethod.LUMEN)
    setp("reflection_method", unreal.ReflectionMethod.LUMEN)
    ppv.set_editor_property("settings", s)

    # Shots -------------------------------------------------------------------------------
    shot_cls = load_class("/Script/AshlarDemo.AshlarShotCamera")
    def shot(name, order, location, look_at, focal, aperture, drift=(0, 0, 0), drift_yaw=0.0, seconds=14.0, offset=0.0):
        loc = unreal.Vector(*location)
        rot = unreal.MathLibrary.find_look_at_rotation(loc, unreal.Vector(*look_at))
        rot = unreal.Rotator(roll=0.0, pitch=rot.pitch, yaw=rot.yaw + offset * 35.0 / focal)
        cam = actors.spawn_actor_from_class(shot_cls, loc, rot)
        cam.set_actor_label("Shot_" + name)
        cam.set_folder_path("Shots")
        cam.set_editor_property("shot_name", name)
        cam.set_editor_property("order", order)
        cam.set_editor_property("drift", unreal.Vector(*drift))
        cam.set_editor_property("drift_yaw", drift_yaw)
        cam.set_editor_property("drift_seconds", seconds)
        comp = cam.get_cine_camera_component()
        comp.set_editor_property("current_focal_length", focal)
        comp.set_editor_property("current_aperture", aperture)
        focus = comp.get_editor_property("focus_settings")
        focus.set_editor_property("focus_method", unreal.CameraFocusMethod.MANUAL)
        focus.set_editor_property("manual_focus_distance", (unreal.Vector(*look_at) - loc).length())
        comp.set_editor_property("focus_settings", focus)
        return cam

    # With the chat on screen the level is the left 56% of the frame: those shots aim right of
    # their subject so it sits in the middle of the visible part.
    chat = 12.7
    shot("hero", 0, (-190, 30, 170), (630, -80, 192), 30.0, 5.6, drift=(0, -36, 0), seconds=16.0, offset=chat)
    shot("screen", 1, (232, -20, 246), (630, -20, 246), 35.0, 8.0, drift=(14, 0, 0), seconds=20.0)
    shot("bench", 2, (300, 40, 124), (556, -150, 92), 35.0, 4.0, drift=(0, -24, 0), seconds=14.0, offset=chat)
    shot("lantern", 3, (436, -78, 108), (556, -150, 100), 55.0, 2.0, drift=(0, 18, 0), drift_yaw=-3.0, seconds=12.0)
    shot("wide", 4, (-360, 400, 190), (640, -110, 190), 24.0, 8.0, drift=(30, -26, 0), seconds=16.0)

    world = editor.get_editor_world()
    ok = unreal.EditorLoadingAndSavingUtils.save_map(world, MAP)
    log("map saved: %s (%s)" % (MAP, ok))


def main():
    for folder in (ROOT, MESHES, MATERIALS, "/Game/Maps"):
        if not eal.does_directory_exist(folder):
            eal.make_directory(folder)
    meshes = build_meshes()
    mats = build_materials()
    build_map(meshes, mats)
    log("done")


main()
