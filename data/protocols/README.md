# Wayland desktop protocol

`wlr-layer-shell-unstable-v1.xml` is vendored from
<https://gitlab.freedesktop.org/wlroots/wlr-protocols>, mirrored at
<https://github.com/swaywm/wlr-protocols/blob/master/unstable/wlr-layer-shell-unstable-v1.xml>.
Its copyright and permissive license are included in the XML.
The local argument name `namespace_` avoids a C++ keyword in the generated client
header; this identifier change does not change the wire protocol.

The optional Wayland build generates its client bindings with `wayland-scanner`.
XDG shell, viewporter, and fractional-scale definitions come from the installed
`wayland-protocols` package. XDG shell is needed to resolve layer-shell's popup
interface references, even though the wallpaper does not create popups.
