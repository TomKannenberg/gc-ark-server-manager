AllowedCheatersURL

name = AllowedCheatersURL
type = string with a URL
default = N/A
cli = Yes
inASA = No
inASE = Yes
Alternative to ''AllowedCheaterSteamIDs.txt'' (see [[#Administrator_Whitelisting|Administrator Whitelisting]]) using a web resource (e.g.: official uses http://arkdedicated.com/globaladmins.txt). The interval at which the server queries the resource to check for admin list update is defined by <code>UpdateAllowedCheatersInterval</code> '''Note:''' it supports the HTTP protocol only (HTTPS is not supported). Undocumented by Wildcard.
