-ActiveEvent=<eventname>

name = -ActiveEvent
type = string
default =
cli = Yes
inASA = Yes
inASE = Yes


Enables a specified event or enables the event's colours palette on wild creatures. Only one can be specified and active at a time. Only the <code>WinterWonderland</code> event is still fully working in the game. Events marked red no longer even apply the colour modifications.
<table class="wikitable">
<tr><th>eventname</th><th>Description</th></tr>
<tr class="redish-background"><td><code>ark7th</code></td><td>Allows for [[ARK: 7th Anniversary]] to be activated.</td></tr>
<tr class="redish-background"><td><code>ARKaeology</code></td><td>Allows for [[ARK: ARKaeology]] to be activated.</td></tr>
<tr class="redish-background"><td><code>birthday</code></td><td>Allows for [[ARK: 5th Anniversary]] to be activated.</td></tr>
<tr><td><code>Easter</code></td><td>Allows for [[ARK: Eggcellent Adventure 7]] to be activated.</td></tr>
<tr><td><code>FearEvolved</code></td><td>Allows for [[ARK: Fear Evolved 6]] to be activated.</td></tr>
<tr class="redish-background"><td><code>ExtinctionChronicles</code></td><td>Allows for [[Extinction Chronicles]] to be activated.</td></tr>
<tr><td><code>PAX</code></td><td>Allows for [[ARK: PAX Party]] to be activated.</td></tr>
<tr><td><code>Summer</code></td><td>Allows for [[ARK: Summer EVO]] to be activated.</td></tr>
<tr><td><code>TurkeyTrial</code></td><td>Allows for [[ARK: Turkey Trial 6]] to be activated.</td></tr>
<tr><td><code>vday</code></td><td>Allows for [[Valentine's EVO Event]] to be activated.</td></tr>
<tr><td><code>WinterWonderland</code></td><td>Allows for [[ARK: Winter Wonderland 7]] to be activated.</td></tr>
<tr><td><code>None</code></td><td>Disables normally active event. It is suggested to use this setting to completely turn off unwanted event references in server memory, like skin crafting.</td></tr>
</table>
''The last event to feature this option was [[ARK: Winter Wonderland 7]].''<br/>
'''Note:''' If you don't want to activate the event, but still want the wild creatures to have the event colors, use the option <code>ActiveEventColors</code> from [[#DynamicConfig|Dynamic Config]] instead.<br/>
{{gamelink|asa}}: Obsolete, use <code>-mods</code> argument instead. Adding <code>ActiveEvent=</code> in the [[#GameUserSettings.ini|GameUserSettings.ini]] file has no effect.