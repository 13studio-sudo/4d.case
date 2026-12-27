# Claude + 4D CASE RENDERING (MCP)

4D CASE RENDERING serves a local JSON-RPC API on `127.0.0.1:47410` (local connections only), the same design as
4D CASE's. `python\mcp\case4dr_mcp.py` turns it into an MCP server, so Claude can read the studio, place
softboxes / strips / boards / flags / walls, change the floor, background, camera and materials, look at the
viewport and render. Every change shows up live, is logged in LOG and can be undone with Ctrl+Z.

## Connect

Needs Python 3 (standard library only). In the app open **SETTINGS (gear) > Control**: it shows the exact
command / config with this folder's path and has Copy buttons. The orange dot next to the gear turns green
when a client is connected.

Claude Code:

    claude mcp add 4dcase-rendering -e CASE4DR_PORT=47410 -- python "<folder>/python/mcp/case4dr_mcp.py"

Claude Desktop (`claude_desktop_config.json`):

    {"mcpServers": {"4dcase-rendering": {"command": "python",
      "args": ["<folder>/python/mcp/case4dr_mcp.py"], "env": {"CASE4DR_PORT": "47410"}}}}

## Ask

Attach a reference photo and say what you want, for example:

- "Please build the studio using the dual lighting reference image I uploaded."
- "Make a zebra room but with the stripes at 45 degrees and a bit warmer."
- "Light it like a white-cyclorama catalogue shot, then render 4K."
- "Put the fairing in automotive clay tan and the rims in brushed aluminium."
- "Here is a photo of the livery (C:\refs\livery.png): grab the stickers and put them on the bike, both sides."
- "Put my logo C:\logos\logo.png on the left side of the fairing, 30 cm wide, slightly transparent."

Claude reads the scene (`get_scene`), starts from a studio or from empty, adds and moves lights, takes
`screenshot`s to compare with your reference, adjusts, and saves the result to My studios.

## Tools

get_scene, screenshot, set_studio, add_light, update_light, delete_light, set_environment, set_floor,
set_camera, set_image, list_materials, assign_material, edit_material, add_sticker, update_sticker, delete_sticker,
set_reference, get_reference, grab_stickers, place_grabbed_stickers,
save_studio, render_still,
render_status, render_cancel, command (any API method; `help` lists them).

## Python

    import case4dr
    app = case4dr.connect()
    app.call("studio.set", name="Zebra Light Room")
    app.call("light.add", type="strip", azimuth=150, elevation=25, intensity=18)
