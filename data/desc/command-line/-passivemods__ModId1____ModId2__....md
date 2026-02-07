-passivemods=<ModId1>[,<ModId2>[...]]

name = -passivemods
type = list
default =
cli = Yes
inASA = Yes
inASE = Yes


This option disables a mod's functionality while still loading its data. This is useful if, for example, you want to have S-Dinos on Astraeos in your cluster but prevent them from spawning on The Island while still allowing them to be transferred back and forth.

*Note: The -passivemods function works the same as the regular mod list and will download the specified mod. It does not require the passive mod to also be in the regular mods list. [https://ark.wiki.gg/wiki/Talk:Server_configuration#Passive_Mods_Do_not_need_-mods=]