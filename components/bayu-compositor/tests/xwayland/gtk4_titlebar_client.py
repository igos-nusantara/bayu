# A GTK4 window with client-side decorations, as in issue #155 (Flatpak GTK4
# and libadwaita apps). It reports where its close button is drawn and where
# a click lands, both in the coordinates of its toplevel surface (X window or
# wl_surface), so a test can compare them without reading pixels.
#
#   BUTTON <x> <y> <width> <height>   the close button, whenever it moves
#   PRESS <x> <y>                     each primary press on the window
#   CLOSE                             the close button was activated
import sys
import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Graphene", "1.0")
from gi.repository import GLib, Graphene, Gtk

title = sys.argv[1] if len(sys.argv) > 1 else "gtk4-titlebar"
# "adw": a libadwaita window, whose header bar is part of its content.
adwaita = len(sys.argv) > 2 and sys.argv[2] == "adw"
loop = GLib.MainLoop()
# An icon theme by name, as the desktop's settings portal would hand it over.
if len(sys.argv) > 3:
    Gtk.Settings.get_default().set_property("gtk-icon-theme-name", sys.argv[3])
if adwaita:
    gi.require_version("Adw", "1")
    from gi.repository import Adw
    Adw.init()
    window = Adw.Window(title=title)
    header = Adw.HeaderBar()
    header.set_decoration_layout(":close")
    view = Adw.ToolbarView()
    view.add_top_bar(header)
    view.set_content(Gtk.Label(label="Bayu #155"))
    window.set_content(view)
else:
    window = Gtk.Window(title=title)
    header = Gtk.HeaderBar()
    # Only a close button, at the right end.
    header.set_decoration_layout(":close")
    window.set_titlebar(header)
    window.set_child(Gtk.Label(label="Bayu #155"))
window.set_default_size(320, 200)


def surface_offset():
    # From the window widget's origin to its surface's: the client's shadow.
    x, y = window.get_surface_transform()
    return x, y


def find_close(widget):
    if isinstance(widget, Gtk.Button) and "close" in widget.get_css_classes():
        return widget
    child = widget.get_first_child()
    while child:
        found = find_close(child)
        if found:
            return found
        child = child.get_next_sibling()
    return None


last = None


def report():
    # Again whenever it moves, as after a resize from the compositor.
    global last
    button = find_close(header)
    if button:
        ok, bounds = button.compute_bounds(window)
        if ok and bounds.get_width() > 0:
            dx, dy = surface_offset()
            now = (round(bounds.get_x() + dx), round(bounds.get_y() + dy),
                   round(bounds.get_width()), round(bounds.get_height()))
            if now != last:
                last = now
                print("BUTTON %d %d %d %d" % now, flush=True)
    return True


def pressed(gesture, n, x, y):
    dx, dy = surface_offset()
    print("PRESS %d %d" % (round(x + dx), round(y + dy)), flush=True)


click = Gtk.GestureClick()
click.set_propagation_phase(Gtk.PropagationPhase.CAPTURE)
click.connect("pressed", pressed)
window.add_controller(click)


def close_request(*_):
    print("CLOSE", flush=True)
    loop.quit()
    return False


window.connect("close-request", close_request)
window.connect("map", lambda *_: GLib.timeout_add(50, report))
window.present()
GLib.timeout_add_seconds(30, loop.quit)
loop.run()
