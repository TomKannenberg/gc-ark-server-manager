-imprintlimit=101

name = -imprintlimit
type = int
default =
cli = Yes
inASA = Yes
inASE = Yes


Automatically destroys creatures exceeding the imprinting bonus limit specified, in %. It is recommended going 1% higher (101) to catch potential floating-point errors, especially when working with custom imprinting rates.