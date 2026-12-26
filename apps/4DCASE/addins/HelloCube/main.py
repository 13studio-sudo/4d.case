"""HelloCube — example 4D CASE add-in.

Adds an ADD-INS toolbar button. Each click builds a filleted cube next to the
previous one. Run it from Scripts and Add-Ins (Shift+S) or the cmd line:
    addin HelloCube
"""
import case4d

app = case4d.connect()
app.add_command("hello_cube", "Hello Cube")
app.log(text="HelloCube ready - click the ADD-INS button")

count = 0
for ev in app.events():
    if ev.get("type") == "command" and ev.get("id") == "hello_cube":
        size = 20
        app.box(w=size, d=size, h=size, x=count * (size + 10), y=0)
        app.fillet(r=3)
        count += 1
        app.log(text="HelloCube: cube %d built" % count)
