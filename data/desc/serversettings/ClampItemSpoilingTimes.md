ClampItemSpoilingTimes

name = ClampItemSpoilingTimes
type = boolean
default = False
cli = Yes
inASA = Yes
inASE = Yes
If <code>True</code>, clamps all spoiling times to the items' maximum spoiling times. Useful if any infinite-spoiling exploits were used on the server and you wish to clean them up. Could potentially cause issues with mods that alter spoiling time, hence it is an option.
version = [[254.944]]
