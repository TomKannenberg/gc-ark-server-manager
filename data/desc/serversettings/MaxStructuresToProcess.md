MaxStructuresToProcess

name = MaxStructuresToProcess
type = integer
default = 0
cli = Yes
inASA = Unknown
inASE = Yes
Controls the max batch size of structures to process (e.g.: culling, building graphs modifications, etc) at each server tick. Leaving at 0 (default behaviour) will force the server to process all structures in queue. It's a trade-off between how much can cost a server tick (worst case scenario) and simulation accuracy. Official set it to 5000. Undocumented by Wildcard.
