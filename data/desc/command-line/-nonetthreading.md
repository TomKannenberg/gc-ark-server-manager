-nonetthreading

name = -nonetthreading
type = bool
default =
cli = Yes
inASA = Yes
inASE = Yes


Option for <code>?bRawSockets</code> servers to only utilize a single thread for networking (useful to improve performance for machines with more servers than CPU cores, on Linux in particular). ''Deprecated with patch [[271.17]] and no longer present in the executable code''.