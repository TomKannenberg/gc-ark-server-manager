-forcenetthreading

name = -forcenetthreading
type = bool
default =
cli = Yes
inASA = Yes
inASE = Yes


Defaulted dedicated server <code>?bRawSockets</code> mode to '''not''' use threaded networking, seemed to generally be a net performance loss. Use this to forcefully enable it. ''Deprecated since [[311.78]].''