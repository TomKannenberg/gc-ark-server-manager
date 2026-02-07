-usestore

name = -usestore
type = bool
default =
cli = Yes
inASA = Yes
inASE = Yes


Same basic behaviour of official (non-legacy) servers on handling player characters data: character profile file (.arkprofile) is not saved separately from map save (.ark), nor its backup. When necessary (e.g.: a character just transferred or a new character has been created) a temporary character profile file is created and kept until next world-save. Tribe profiles are stored in a different format (.arktributetribe). Allows <code>-BackupTransferPlayerDatas</code> option (for fully mimic official servers save behaviour). Use the option <code>-converttostore</code> to convert previous non stored data to stored data.  '''This option must be used to correctly load the [[2023_official_server_save_files|Official 2023 Server saves]] backups''' along with <code>-newsaveformat</code>.