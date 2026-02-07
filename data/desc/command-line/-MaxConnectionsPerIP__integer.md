-MaxConnectionsPerIP=<integer>

name = -MaxConnectionsPerIP
type = int
default =
cli = Yes
inASA = Yes
inASE = Yes


Sets a limit of users connected to the server with the same IP at the same time. By default is -1 (virtually unlimited). If an IP reaches such value, any players trying to connect next with such IP will get a connect timeout. Undocumented by Wildcard.
}}