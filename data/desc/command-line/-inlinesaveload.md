-inlinesaveload

name = -inlinesaveload
type = bool
default =
cli = Yes
inASA = Yes
inASE = Yes


Fixed a save game corruption case with large saves: this is experimental, so try with this command, if you have any saves that don?t load. We?ll formally roll this loader change out in a subsequent patch after ''(Wildcard is)'' 100% certain it has no side effects. ''It should be no more needed, and is considered deprecated''.