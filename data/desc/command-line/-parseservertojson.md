-parseservertojson

name = -parseservertojson
type = bool
default =
cli = Yes
inASA = Yes
inASE = Yes


Dumps at start-up the loading server save to a JSON file located at ''Saved/Logs/AuditLogs'' and named ''AuditLog_%s.json'' where ''%s'' is the current UTC date-time. Useful for debugging purposes. '''Note:''' this will result in a big slowdown of server start-up and a creation of a big JSON file. On big server saves this may result on server hang before start-up even for hours. Undocumented by Wildcard.
}}