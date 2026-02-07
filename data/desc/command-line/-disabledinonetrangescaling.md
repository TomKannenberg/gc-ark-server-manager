-disabledinonetrangescaling

name = -disabledinonetrangescaling
type = bool
default =
cli = Yes
inASA = Yes
inASE = Yes


Disables creature's network replication range optimization.
Detailed explanation : On dedicated servers the network replication range is scaled dynamically based on the amount of connected players (Note: On PvP servers this replication range is scaled only for small tamed creatures and wild creatures, rather than all tames). The scaling of replication range allows to improve performances for servers with a high amount of connected players. This optimization can be disabled by adding <code>-disabledinonetrangescaling</code> in server startup options.