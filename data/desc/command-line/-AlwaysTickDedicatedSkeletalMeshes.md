-AlwaysTickDedicatedSkeletalMeshes

name = -AlwaysTickDedicatedSkeletalMeshes
type = bool
default =
cli = Yes
inASA = Yes
inASE = Yes


Disables optimization to dynamically not tick idle/inactive creature animations on the dedicated server based on server frame rate (only becomes active when server is low FPS). '''Note''': side-effects can include inaccurate collisions for idle creatures on the client versus the server (such as inaccurate jumping position while standing on an inactive/idle Brontosaurus and jumping on its tail as it sits in your base).