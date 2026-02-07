AutoPvEStartTimeSeconds

name = AutoPvEStartTimeSeconds
type = int
default =
cli = No
inASA = Yes
inASE = Yes


States when the [[PvE]] mode should start in a [[PvP|PvPvE]] server. Valid values are from 0 to 86400. Options <code>bAutoPvETimer</code>, <code>bAutoPvEUseSystemTime</code> and <code>AutoPvEStopTimeSeconds</code> must also be set. '''Note:''' although at code level it is defined as a floating point number, it is suggested to use an integer instead.