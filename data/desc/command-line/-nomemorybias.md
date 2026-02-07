-nomemorybias

name = -nomemorybias
type = bool
default =
cli = Yes
inASA = Yes
inASE = Yes


Reduced client game memory usage by about 600 MB system and 600 MB GPU RAM! (all meshes now stream LOD's dynamically). This could potentially have a small runtime performance impact, so to use the old method (more RAM usage but no potential performance loss), launch with this option. '''Using this option on server will not override clients' behaviour, nor bring any benefit.'''