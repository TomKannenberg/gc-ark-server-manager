?GameModIds=<ModID1>[,<ModID2>[...]]

name = ?GameModIds
type = list
default =
cli = Yes
inASA = Yes
inASE = Yes


Steam only. Specifies the order and which mods are loaded, <code>ModIDs</code> need to be separated with commas (<code>,</code>). Mod priority is in descending order left to right (the left-most ID is the top priority mod). It is suggested to use instead the <code>ActiveMods</code> under <code>[ServerSettings]</code> of ''GameUserSettings.ini''.<br/>
{{Gamelink|sa}}: Obsolete, use argument <code>-mods</code> instead.