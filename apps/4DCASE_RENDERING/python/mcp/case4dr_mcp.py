#!/usr/bin/env python3
"""4D CASE RENDERING MCP server (stdio) — lets Claude build and light the photo studio.

Claude Code:
    claude mcp add 4dcase-rendering -e CASE4DR_PORT=47410 -- python "<folder>/python/mcp/case4dr_mcp.py"
Claude Desktop (claude_desktop_config.json):
    {"mcpServers": {"4dcase-rendering": {"command": "python",
                    "args": ["<folder>/python/mcp/case4dr_mcp.py"], "env": {"CASE4DR_PORT": "47410"}}}}
(SETTINGS > Control in the app copies both with the right folder.)

Needs 4D CASE RENDERING running (it serves JSON-RPC on 127.0.0.1:CASE4DR_PORT).
Standard library only. Protocol: MCP over newline-delimited JSON-RPC 2.0.
"""
import base64
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import case4dr  # noqa: E402

ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))


def _version():
    try:
        with open(os.path.join(ROOT, "VERSION"), encoding="utf-8") as f:
            return f.read().strip()
    except OSError:
        return case4dr.__version__


SERVER_INFO = {"name": "4dcase-rendering", "version": _version()}
_client = None


def call(method, **params):
    global _client
    try:
        if _client is None:
            _client = case4dr.connect(retries=4)
        return _client.call(method, **params)
    except OSError:
        _client = None
        raise


def text(obj):
    return [{"type": "text", "text": obj if isinstance(obj, str) else json.dumps(obj, indent=1, ensure_ascii=False)}]


COLOR = {"description": "\"#RRGGBB\" (sRGB) or [r,g,b] linear 0..1"}
LIGHT_FIELDS = {
    "type": {"type": "string", "enum": ["softbox", "strip", "board", "flag", "wall"],
             "description": "softbox / strip emit light; board = white bounce card; flag = black card (kills reflections); wall = room surface"},
    "name": {"type": "string"},
    "azimuth": {"type": "number", "description": "degrees around the vehicle (0 = +Z side, 90 = +X)"},
    "elevation": {"type": "number", "description": "degrees above the floor plane (90 = straight above)"},
    "distance": {"type": "number", "description": "metres from the aim target (vehicle centre)"},
    "roll": {"type": "number", "description": "degrees around the light's own axis (turn a strip)"},
    "target": {"type": "array", "items": {"type": "number"}, "description": "aim point [x,y,z] in metres"},
    "position": {"type": "array", "items": {"type": "number"}, "description": "free placement [x,y,z] (use with look_at or facing)"},
    "look_at": {"type": "array", "items": {"type": "number"}},
    "facing": {"type": "array", "items": {"type": "number"}, "description": "direction the light shines / the card faces"},
    "width": {"type": "number", "description": "metres"}, "height": {"type": "number", "description": "metres"},
    "intensity": {"type": "number", "description": "radiance; softboxes ~2-8, strips ~10-25"},
    "temperature": {"type": "number", "description": "Kelvin, 6500 neutral"},
    "softness": {"type": "number", "description": "0..1 edge falloff (diffusion)"},
    "edge_brightness": {"type": "number", "description": "0..1 brightness left at the edges when softness is above 0 (default 0.35)"},
    "beam_angle": {"type": "number", "description": "degrees; 180 = open softbox, 30-60 = spotlight / honeycomb grid (pool on the floor)"},
    "tint": COLOR, "color": dict(COLOR, description="board / wall colour"),
    "visible_to_camera": {"type": "boolean", "description": "false = only seen in reflections (default)"},
    "two_sided": {"type": "boolean"}, "enabled": {"type": "boolean"}, "group": {"type": "string"},
}

TOOLS = [
    {"name": "get_scene", "description": "Read the whole studio: vehicle box (centre, size in metres, Y up), camera, environment, every light / board / "
                                         "wall with its placement, and the parts with their materials. Call this first.",
     "inputSchema": {"type": "object", "properties": {}}},
    {"name": "screenshot", "description": "Render the current viewport (waits for enough samples, denoised) and return it as an image so you can "
                                          "compare it with the reference. Use after every few changes.",
     "inputSchema": {"type": "object", "properties": {"samples": {"type": "integer", "description": "default 64; 16 for a quick look"}}}},
    {"name": "set_studio", "description": "Start from a built-in studio (Dark Studio, Black Infinity, Grey Studio, White Cyclorama, Grid Light Room, "
                                          "Zebra Light Room, Wind Tunnel, Clay Model Room, Wood Model Room, Design Showroom, Light Arches, Warm Seamless, Light Beam, Hard Side Light, "
                                          "Rim Silhouette, Soft Backlight, Aircraft Hangar, Race Garage, Blue Vignette) or a saved one. The last eight are set up for the current camera, "
                                          "so set_camera first; "
                                          "name 'empty' removes every light so you can build from scratch.",
     "inputSchema": {"type": "object", "properties": {"name": {"type": "string"}}, "required": ["name"]}},
    {"name": "add_light", "description": "Add a softbox, strip, reflection board, black flag or wall. Aimed placement (azimuth / elevation / "
                                         "distance around the vehicle) keeps it pointed at the vehicle.",
     "inputSchema": {"type": "object", "properties": LIGHT_FIELDS}},
    {"name": "update_light", "description": "Change a light / board / wall by name (any add_light field; new_name to rename).",
     "inputSchema": {"type": "object", "properties": dict(LIGHT_FIELDS, light={"type": "string", "description": "current name"},
                                                           new_name={"type": "string"}), "required": ["light"]}},
    {"name": "delete_light", "description": "Remove a light / board / wall by name.",
     "inputSchema": {"type": "object", "properties": {"light": {"type": "string"}}, "required": ["light"]}},
    {"name": "set_environment", "description": "Background and whole-studio settings: brightness (multiplies every light), warmth (K added), gradient "
                                               "top / horizon / bottom colours, background gradient|color|hdri, background_color, hdri path, "
                                               "hdri_rotation, hdri_intensity.",
     "inputSchema": {"type": "object", "properties": {
         "brightness": {"type": "number"}, "warmth": {"type": "number"}, "top": COLOR, "horizon": COLOR, "bottom": COLOR,
         "intensity": {"type": "number"}, "background": {"type": "string", "enum": ["gradient", "color", "hdri"]},
         "background_color": COLOR, "hdri": {"type": "string"}, "hdri_rotation": {"type": "number"}, "hdri_intensity": {"type": "number"},
         "haze": {"type": "number", "description": "0..40: smoke in the air, light beams show (1 thin, 5 stage haze)"}, "haze_variation": {"type": "number"},
         "floating_dust": {"type": "number", "description": "0..1: dust grains in the light"}, "dust_size_mm": {"type": "number"}}}},
    {"name": "set_floor", "description": "Studio floor: color, reflection 0..1, blur 0..0.6 (0 = mirror), fade_radius metres (infinity-cove fade), "
                                         "pattern plain|wood|concrete|grid|turntable|tiles|rough concrete, pattern_color, pattern_scale, platform [x, z] metres "
                                         "(tiles only: polished concrete around the tiled area, [0,0] = tiles everywhere).",
     "inputSchema": {"type": "object", "properties": {
         "enabled": {"type": "boolean"}, "color": COLOR, "reflection": {"type": "number"}, "blur": {"type": "number"},
         "fade_radius": {"type": "number"}, "pattern": {"type": "string"}, "pattern_color": COLOR, "pattern_scale": {"type": "number"},
         "platform": {"type": "array", "items": {"type": "number"}}}}},
    {"name": "set_camera", "description": "Orbit camera: yaw (degrees around the vehicle), pitch (degrees up), distance (m), target [x,y,z], "
                                          "focal_length_mm, dof, fstop, focus_distance. view = front|back|left|right|top|home snaps; fit = true frames the vehicle.",
     "inputSchema": {"type": "object", "properties": {
         "yaw": {"type": "number"}, "pitch": {"type": "number"}, "distance": {"type": "number"},
         "target": {"type": "array", "items": {"type": "number"}}, "focal_length_mm": {"type": "number"}, "dof": {"type": "boolean"},
         "fstop": {"type": "number"}, "focus_distance": {"type": "number"}, "view": {"type": "string"}, "fit": {"type": "boolean"}}}},
    {"name": "set_image", "description": "Exposure (EV), tonemap aces|agx|soft|linear, contrast, saturation; the photograph: look preset, or glow, vignette, grain, "
                                         "fringe (0..1) and white_balance (-1 cold .. 1 warm).",
     "inputSchema": {"type": "object", "properties": {"exposure": {"type": "number"}, "tonemap": {"type": "string"},
                                                      "contrast": {"type": "number"}, "saturation": {"type": "number"},
                                                      "look": {"type": "string", "enum": ["clean", "photo", "film", "night race"]},
                                                      "glow": {"type": "number"}, "vignette": {"type": "number"}, "grain": {"type": "number"},
                                                      "fringe": {"type": "number"}, "white_balance": {"type": "number"}}}},
    {"name": "set_condition", "description": "How used the vehicle looks: puts a matching stack of layers (dust, scratches, mud, drops ...) on every material "
                                             "and the floor. perfect removes them.",
     "inputSchema": {"type": "object", "properties": {
         "condition": {"type": "string", "enum": ["perfect", "showroom", "road dust", "24 h race", "rally mud", "rain", "barn find", "preserved racer"]},
         "strength": {"type": "number", "description": "0..2, 1 = normal"}, "floor": {"type": "boolean"}}, "required": ["condition"]}},
    {"name": "list_materials", "description": "Library material names (optionally one category: Paint, Metal, Glass, Plastic, Rubber, Carbon, "
                                              "Interior, Clay, Wood, Prototype (satin silver, satin carbon, lime green, gold), Photo (cast metal, tyre rubber, exhaust, nylon), RC Car (milled and anodized metals, screws, carbon plate, foam, belt), Real (worn and dirty, made of layers), Light).",
     "inputSchema": {"type": "object", "properties": {"category": {"type": "string"}}}},
    {"name": "assign_material", "description": "Put a library material on a part (part), several parts (parts) or the whole vehicle (all).",
     "inputSchema": {"type": "object", "properties": {"material": {"type": "string"}, "part": {"type": "string"},
                                                      "parts": {"type": "array", "items": {"type": "string"}}, "all": {"type": "boolean"}},
                     "required": ["material"]}},
    {"name": "edit_material", "description": "Change the material of a part: base_color, metallic, roughness, clearcoat, clearcoat_roughness, "
                                             "flakes, flake_color, transmission, emission, emission_strength, opacity. Layers stack on top without limit: add_layer {kind: dust | mud | "
                                             "scratches | swirl marks | orange peel | stone chips | edge wear | smudges | streaks | water drops | wet film | paint / rust | texture, "
                                             "amount, coverage, scale, height, color, roughness, metallic, up, low, crevice, edge, low_height, breakup, direction, seed, tex_color, "
                                             "tex_roughness, tex_normal, tex_scale}, update_layer {index, ...}, remove_layer index, layers [...] replaces all.",
     "inputSchema": {"type": "object", "properties": {"part": {"type": "string"}, "base_color": COLOR, "metallic": {"type": "number"},
                                                      "roughness": {"type": "number"}, "clearcoat": {"type": "number"},
                                                      "clearcoat_roughness": {"type": "number"}, "flakes": {"type": "number"},
                                                      "flake_color": COLOR, "transmission": {"type": "number"}, "emission": COLOR,
                                                      "emission_strength": {"type": "number"}, "opacity": {"type": "number"},
                                                      "layers": {"type": "array", "items": {"type": "object"}}, "add_layer": {"type": "object"},
                                                      "update_layer": {"type": "object"}, "remove_layer": {"type": "integer"}},
                     "required": ["part"]}},
    {"name": "add_sticker", "description": "Put a PNG / JPG sticker (decal) on the vehicle. It is projected onto the surface the ray hits: "
                                           "from = camera | +x | -x | +y | -y | +z | -z (where it is projected from), part = only that part, "
                                           "at = [x,y,z] world point to aim at (default the part centre). width in metres (height follows the image).",
     "inputSchema": {"type": "object", "properties": {
         "image": {"type": "string", "description": "full path of the image"}, "part": {"type": "string"}, "from": {"type": "string"},
         "at": {"type": "array", "items": {"type": "number"}}, "width": {"type": "number"}, "rotation": {"type": "number"},
         "opacity": {"type": "number"}, "roughness": {"type": "number"}, "metallic": {"type": "number"}, "tint": COLOR,
         "name": {"type": "string"}, "any_part": {"type": "boolean"}}, "required": ["image"]}},
    {"name": "update_sticker", "description": "Change a sticker: width, height, rotation, opacity or transparency, roughness, metallic, tint, "
                                              "visible, flip_x, flip_y, depth, slide [du, dv] metres along the surface, new_name.",
     "inputSchema": {"type": "object", "properties": {
         "sticker": {"type": "string"}, "width": {"type": "number"}, "height": {"type": "number"}, "rotation": {"type": "number"},
         "opacity": {"type": "number"}, "transparency": {"type": "number"}, "roughness": {"type": "number"},
         "metallic": {"type": "number"}, "tint": COLOR, "visible": {"type": "boolean"}, "flip_x": {"type": "boolean"},
         "flip_y": {"type": "boolean"}, "depth": {"type": "number"},
         "slide": {"type": "array", "items": {"type": "number"}}, "new_name": {"type": "string"}}, "required": ["sticker"]}},
    {"name": "delete_sticker", "description": "Remove a sticker by name.",
     "inputSchema": {"type": "object", "properties": {"sticker": {"type": "string"}}, "required": ["sticker"]}},
    {"name": "set_reference", "description": "Load a reference photo of a livery (full path) into the sticker grabber and get it back "
                                             "as an image. Box coordinates for grab_stickers / place_grabbed_stickers are pixels of this image.",
     "inputSchema": {"type": "object", "properties": {"path": {"type": "string"}}, "required": ["path"]}},
    {"name": "get_reference", "description": "The current reference photo (the one the designer dropped into the app's STICKER GRABBER) as an image, "
                                             "with its size. Box coordinates are pixels of this image.",
     "inputSchema": {"type": "object", "properties": {}}},
    {"name": "grab_stickers", "description": "Cut stickers / logos out of the reference photo into transparent PNGs: for each one give a name and a box "
                                             "[x0, y0, x1, y1] (pixels of the reference image from get_reference), drawn a little larger than the "
                                             "logo. The paint behind it is removed automatically (background auto), or give background '#RRGGBB' / 'none'. "
                                             "split = cut a box with several separate words into pieces. Returns a numbered contact sheet image to check.",
     "inputSchema": {"type": "object", "properties": {
         "stickers": {"type": "array", "items": {"type": "object", "properties": {
             "name": {"type": "string"}, "box": {"type": "array", "items": {"type": "number"}}, "background": {"type": "string"},
             "tolerance": {"type": "number"}, "split": {"type": "boolean"}, "part": {"type": "string"}}, "required": ["box"]}},
         "clear": {"type": "boolean", "description": "forget earlier grabs first"}}, "required": ["stickers"]}},
    {"name": "place_grabbed_stickers", "description": "Put the grabbed stickers on the vehicle where they are in a side / top view photo. vehicle_box = "
                                                      "[x0, y0, x1, y1] of the whole vehicle in the photo (front-most to rear-most tyre, top to the ground); "
                                                      "side = which side the photo shows (+z, -z, +x, -x, top; get_scene and a screenshot from set_camera "
                                                      "view left/right tell you); flip = the vehicle faces the other way than the model; mirror = also on "
                                                      "the other side. Returns how many were placed; check with screenshot.",
     "inputSchema": {"type": "object", "properties": {
         "vehicle_box": {"type": "array", "items": {"type": "number"}}, "side": {"type": "string"}, "flip": {"type": "boolean"},
         "mirror": {"type": "boolean"}, "items": {"type": "array", "items": {}}}, "required": ["vehicle_box"]}},
    {"name": "save_studio", "description": "Save the lights, walls, floor and background as a reusable studio (My studios).",
     "inputSchema": {"type": "object", "properties": {"name": {"type": "string"}}, "required": ["name"]}},
    {"name": "render_still", "description": "Start a hi-res render (PNG) of the current camera; returns the file path. render_status follows it.",
     "inputSchema": {"type": "object", "properties": {"width": {"type": "integer"}, "height": {"type": "integer"},
                                                      "samples": {"type": "integer"}, "path": {"type": "string"}}}},
    {"name": "render_status", "description": "Progress of the running render.", "inputSchema": {"type": "object", "properties": {}}},
    {"name": "render_cancel", "description": "Stop the running render; its picture is not kept.", "inputSchema": {"type": "object", "properties": {}}},
    {"name": "command", "description": "Run any app command (help lists them all with their parameters), e.g. method='studio.rotate' "
                                       "params={'degrees': 30}; 'undo'; 'part.show'; 'camera.save_view'; 'model.import'.",
     "inputSchema": {"type": "object", "properties": {"method": {"type": "string"}, "params": {"type": "object"}}, "required": ["method"]}},
]

INSTRUCTIONS = """Drive the 4D CASE RENDERING photo studio (real-time path tracer for vehicle design).
World: metres, Y up, the vehicle stands on the floor at y = 0 and is centred at the vehicle 'centre' from get_scene.
Workflow for 'build the studio like this reference image':
1. get_scene (vehicle size, camera, current lights) and screenshot to see the start.
2. Read the reference: where are the highlights and reflections on the bodywork, how hard are they (softbox vs strip),
   is the background black / grey / white, is the floor glossy, where is the key light, is there a rim light?
   Dual lighting = two main sources, typically two strips or softboxes on opposite sides / above-behind.
3. set_studio name='empty' (or the closest built-in studio), then add_light for each source.
   Placement: azimuth is measured around the vehicle (0 = +Z side, 90 = +X), elevation above the floor.
   A reflection appears where the light sits mirrored about the surface normal as seen from the camera:
   to light a side panel facing the camera put a large soft source behind the camera, slightly above;
   rim / profile lines come from strips behind the vehicle (azimuth ~ camera yaw + 150..180), elevation 15..35.
   Strips: width ~0.15-0.3 m, height ~1-2.5 m, intensity 12-25. Softboxes: 1-4 m, intensity 2-8.
   Lights are invisible to the camera by default (visible_to_camera=false) but show in reflections.
4. set_environment / set_floor for the background and floor; set_image exposure if needed.
5. screenshot, compare with the reference, adjust (update_light), repeat 2-4 times. Then save_studio.
Livery from a photo ('grab the stickers from this photo and put them on the bike'):
1. get_reference (or set_reference with a path) and look at the photo; get_scene for the parts.
2. grab_stickers with one box per logo (a few pixels larger than the logo; background auto removes the paint).
   Check the contact sheet; redo a sticker with a picked background colour or a different tolerance when needed.
3. place_grabbed_stickers with the vehicle box in the photo and the side it shows; mirror for both sides.
4. screenshot from that side (set_camera view), then update_sticker (slide / width / rotation) to fine-tune.
Every change is undoable in the app (Ctrl+Z) and logged."""


def run_tool(name, a):
    if name == "get_scene":
        return text(call("scene.get"))
    if name == "screenshot":
        res = call("viewport.screenshot", samples=int(a.get("samples", 64)))
        with open(res["path"], "rb") as f:
            data = base64.b64encode(f.read()).decode("ascii")
        return [{"type": "image", "data": data, "mimeType": "image/png"},
                {"type": "text", "text": "viewport %dx%d, %d samples%s" % (res["width"], res["height"], res["samples"],
                                                                          ", denoised" if res.get("denoised") else "")}]
    if name == "set_studio":
        n = a.get("name", "")
        return text(call("studio.empty") if n.lower() in ("empty", "none", "blank") else call("studio.set", name=n))
    if name == "add_light":
        return text(call("light.add", **a))
    if name == "update_light":
        return text(call("light.update", **a))
    if name == "delete_light":
        return text(call("light.delete", light=a["light"]))
    if name == "set_environment":
        return text(call("env.set", **a))
    if name == "set_floor":
        return text(call("floor.set", **a))
    if name == "set_camera":
        a = dict(a)
        if a.pop("fit", False):
            call("camera.fit")
        v = a.pop("view", None)
        if v:
            call("camera.view", name=v)
        return text(call("camera.set", **a) if a else call("camera.get"))
    if name == "set_image":
        return text(call("image.set", **a))
    if name == "set_condition":
        return text(call("vehicle.condition", **a))
    if name == "list_materials":
        return text(call("material.list", **a))
    if name == "assign_material":
        return text(call("material.assign", **a))
    if name == "edit_material":
        return text(call("material.edit", **a))
    if name == "add_sticker":
        return text(call("decal.add", **a))
    if name == "update_sticker":
        return text(call("decal.update", **a))
    if name == "delete_sticker":
        return text(call("decal.delete", sticker=a["sticker"]))
    if name in ("set_reference", "get_reference"):
        res = call("reference.set", path=a["path"]) if name == "set_reference" else call("reference.get")
        with open(res["preview"], "rb") as f:
            data = base64.b64encode(f.read()).decode("ascii")
        return [{"type": "image", "data": data, "mimeType": "image/png"},
                {"type": "text", "text": "reference %dx%d px (box coordinates are pixels of this image)" % (res["width"], res["height"])}]
    if name == "grab_stickers":
        res = call("stickers.grab", **a)
        with open(res["sheet"], "rb") as f:
            data = base64.b64encode(f.read()).decode("ascii")
        return [{"type": "image", "data": data, "mimeType": "image/png"}, {"type": "text", "text": json.dumps(res["stickers"], indent=1)}]
    if name == "place_grabbed_stickers":
        return text(call("stickers.place", **a))
    if name == "save_studio":
        return text(call("studio.save", name=a["name"]))
    if name == "render_still":
        return text(call("render.still", **a))
    if name == "render_status":
        return text(call("render.status"))
    if name == "render_cancel":
        return text(call("render.cancel"))
    if name == "command":
        return text(call(a["method"], **(a.get("params") or {})))
    raise ValueError("unknown tool %s" % name)


def reply(rid, result=None, error=None):
    msg = {"jsonrpc": "2.0", "id": rid}
    if error is not None:
        msg["error"] = error
    else:
        msg["result"] = result
    sys.stdout.write(json.dumps(msg) + "\n")
    sys.stdout.flush()


def main():
    for f in (sys.stdin, sys.stdout):      # MCP is UTF-8, a Windows pipe is not
        f.reconfigure(encoding="utf-8")
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        try:
            req = json.loads(line)
        except ValueError:
            reply(None, error={"code": -32700, "message": "parse error"})
            continue
        if not isinstance(req, dict):
            reply(None, error={"code": -32600, "message": "a request is an object"})
            continue
        method, rid = req.get("method"), req.get("id")
        params = req.get("params") or {}
        if not isinstance(params, dict):
            params = {}
        if rid is None:      # notification
            continue
        try:
            if method == "initialize":
                reply(rid, {"protocolVersion": params.get("protocolVersion", "2025-06-18"),
                            "capabilities": {"tools": {"listChanged": False}}, "serverInfo": SERVER_INFO,
                            "instructions": INSTRUCTIONS})
            elif method == "ping":
                reply(rid, {})
            elif method == "tools/list":
                reply(rid, {"tools": TOOLS})
            elif method == "tools/call":
                try:
                    content = run_tool(params.get("name"), params.get("arguments") or {})
                    reply(rid, {"content": content, "isError": False})
                except KeyError as e:   # an argument the model left out
                    reply(rid, {"content": text("error: the argument %s is missing" % e), "isError": True})
                except Exception as e:  # tool errors are results, not protocol errors
                    reply(rid, {"content": text("error: %s" % e), "isError": True})
            elif method in ("resources/list", "prompts/list"):
                reply(rid, {method.split("/")[0]: []})
            else:
                reply(rid, error={"code": -32601, "message": "method not found: %s" % method})
        except Exception as e:
            reply(rid, error={"code": -32603, "message": str(e)})


if __name__ == "__main__":
    main()
