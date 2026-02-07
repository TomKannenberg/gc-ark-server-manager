DestroyTamesOverTheSoftTameLimit

name = DestroyTamesOverTheSoftTameLimit
type = boolean
default = False
cli = Yes
inASA = Yes
inASE = No
version = [[ARK: Survival Ascended/Patch/33.15|ASA 33.15]]
Dinos above the Soft Tame Server Limit will be marked ?For Cryo? and display an icon and a timer indicating how soon they need to be cryopodded before they are automatically destroyed. Dinos marked and dinos destroyed by this system will be logged in the tribe log. This differs from the standard tame limit, as it still allows new players to join servers and tame creatures above the 5000 limit, whereas previously, they would not have been able to tame or breed creatures at the server cap. You can define the soft tame limit with <code>MaxTamedDinos_SoftTameLimit</code>. You can define the time (in seconds) before tame's autodestruction with <code>MaxTamedDinos_SoftTameLimit_CountdownForDeletionDuration</code>.
