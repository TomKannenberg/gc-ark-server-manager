-GBUsageToForceRestart=<value>

name = -GBUsageToForceRestart
type = string
default =
cli = Yes
inASA = Yes
inASE = Yes


Enabled an out of memory protection for servers. In the event that a server reaches an excessive amount of memory, the world will be forced saved and the server will be restarted to prevent crashes or rollbacks. Replace <code><value></code> with the wanted amount in gigabytes. Setting it to 0 disables.