PreventOfflinePvP

name = PreventOfflinePvP
type = boolean
default = False
cli = Yes
inASA = Yes
inASE = Yes
If <code>True</code>, enables the Offline Raiding Prevention (ORP). When all tribe members are logged off, tribe characters, creature and structures become invulnerable. Creature starvation still applies, moreover, characters and creature can still die if drowned. Despite the name, it works on both [[PvE]] and [[PvP]] game modes. Due to performance reason, it is recommended to set a minimum interval with <code>PreventOfflinePvPInterval</code> option before ORP becomes active. ORP also helps lowering memory and CPU usage on a server. Enabled by default on Official [[PvE]] since [[258.3]]
version = [[242.0]]
