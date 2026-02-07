-PublicIPForEpic=<IPAddress>

name = -PublicIPForEpic
type = string
default =
cli = Yes
inASA = Yes
inASE = Yes


This is the public IP that EGS clients will attempt to connect to, if this option is missing and <code>-MULTIHOME</code> is specified, then EGS clients will attempt to connect to the multihome IP; note that if you're using multihome and specify a non-public IP address, then players will not be able to connect to your server using EGS. Make sure to set a public IP address (e.g.: WAN or external).