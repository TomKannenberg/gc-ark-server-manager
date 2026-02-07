-MapModID=<ModID>

name = -MapModID
type = list
default =
cli = Yes
inASA = Yes
inASE = Yes


Dedicated servers can now optionally load custom maps via <code>ModID</code> directly, rather than having to specify the map name, using this syntax (where the <code>MapModID</code> is the Steam Workshop ID of your custom map, and the GameModIds are the Id?s of the stacked mods you wish to use, in order). <code>ActiveMods</code> must also be set in [[#GameUserSettings.ini|GameUserSettings.ini]].<br/>
{{gamelink|sa}}: Obsolete, use <code>-mods</code> argument instead. ASA no longer uses Steam Workshop mods and <code>ActiveMods</code> does not need to be set.