-ServerPlatform=<plat1>[+<plat2>[...]]

name = -ServerPlatform
type = string
default =
cli = Yes
inASA = Yes
inASE = Yes


Allows the server to accept specified platforms. Options are <code>PC</code> for Steam, <code>PS5</code> for PlayStation 5, <code>XSX</code> for XBOX, <code>WINGDK</code> for Microsoft Store, <code>ALL</code> for crossplay between PC (Steam and Windows Store) and all consoles. With no option specified, crossplay is assumed and <code>ALL</code> platforms will be allowed. Undocumented by Wildcard.<br>Examples: <code>-ServerPlatform=PC</code> or <code>-ServerPlatform=PC+XSX+PS5</code>
}}