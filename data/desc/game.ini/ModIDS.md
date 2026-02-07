ModIDS

name = ModIDS
type = list
default =
cli = No
inASA = Yes
inASE = Yes


Specifies a single Steam Workshop Mods/Maps/TC ID to download/install/update on the server. To handle multiple IDs, multiple lines must be added with the same syntax, each one with the specific workshop ID. Requires <code>-automanagedmods</code> in the command line. Example:
[ModInstaller]
ModIDS=123456789
ModIDS=987654321
ModIDS=147852369
'''Note:''' to active mods it's required to use the <code>ActiveMods</code> options in <code>[ServerSettings]</code> section of ''GameUserSettings.ini'' or in the command line.