AutoDestroyOldStructuresMultiplier

name = AutoDestroyOldStructuresMultiplier
type = float
default = 0.0
cli = Yes
inASA = Unknown
inASE = Yes
Allows auto-destruction of structures only after sufficient "no nearby tribe" time has passed (defined as a multiplier of the Allow Claim period). To enable it, set it to 1.0. Useful for servers to clear off abandoned structures automatically over time. Requires <code>-AutoDestroyStructures</code> command line option to work. The value scales with each structure decay time.
version = [[222.0]]
