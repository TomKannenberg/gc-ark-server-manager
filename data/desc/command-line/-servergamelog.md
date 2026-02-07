-servergamelog

name = -servergamelog
type = bool
default =
cli = Yes
inASA = Yes
inASE = Yes


Enable server admin logs (including support in the RCON). Use RCON command <code>getgamelog</code> to print 100 entries at a time. Also, outputs to dated file in <code>\Logs</code>, adjust max length of the RCON buffer with the option <code>RCONServerGameLogBuffer=600</code>.