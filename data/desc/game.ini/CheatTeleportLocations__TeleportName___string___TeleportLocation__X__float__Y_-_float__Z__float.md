CheatTeleportLocations=(TeleportName="<string>",TeleportLocation=(X=<float>,Y=-<float>,Z=<float>))

name = CheatTeleportLocations=(TeleportName="<string>",TeleportLocation=(X=<float>,Y=-<float>,Z=<float>))
type = float
default =
cli = No
inASA = Yes
inASE = Yes


Creates a named teleport location that can be used with the [[Console commands#TP|TP]] command. The coordinates must be listed in Unreal units, not in-game gps coordinates. Example:
CheatTeleportLocations=(TeleportName="Hightower",TeleportLocation=(X=467967.0,Y=-359082.0,Z=6879.0))
With this example, executing the command <code>cheat TP Hightower</code> will teleport you to the defined coordinates, which (if the map is Ragnarok{{IconLink|ASA|size=25px}}) is the highlands lighthouse.

}}