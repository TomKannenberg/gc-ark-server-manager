-UseServerNetSpeedCheck

name = -UseServerNetSpeedCheck
type = bool
default =
cli = Yes
inASA = Yes
inASE = Yes


It should avoid players to accumulate too much movements data per server tick, discarding the last if those are too many. Can be turned on also with <code>-GUseServerNetSpeedCheck</code> in dynamic config. Enabled on official clusters. May be useful for servers having too many players and stressed on CPU side. Undocumented by Wildcard.
}}