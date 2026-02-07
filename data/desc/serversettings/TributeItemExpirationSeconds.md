TributeItemExpirationSeconds

name = TributeItemExpirationSeconds
type = integer
default = 86400
cli = Yes
inASA = Unknown
inASE = Yes
Set in seconds the expiration timer for uploaded items in ARK Data. If set to 0 or less will revert to default. Check [[#Cross-ARK Data Transfer|Cross-ARK Data Transfer]] for more details. '''Warning''': do not set this option to an insane high value, like more than 31536000 seconds (which is 1 year), as in ARK Data routines this is summed to upload time in Unix Epoch time format. Using really high values will result in overflow and may cause upload time checks to fail and ARK Data deleted. Finally, it is highly suggested to use the same value across all servers in a cluster, otherwise accessing ARK Data from a server with a lower value will result data deletion if in that server the timer is expired.
