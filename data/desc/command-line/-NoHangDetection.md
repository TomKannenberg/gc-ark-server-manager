-NoHangDetection

name = -NoHangDetection
type = bool
default =
cli = Yes
inASA = Yes
inASE = Yes


Prevents the server from shutdown if its start-time takes more than 2700 seconds (45 minutes). Useful for servers with big saves or very slow machines. '''Note:''' this will disabled further server hangs detection.