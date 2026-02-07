-MaxNumOfSaveBackups=<integer>

name = -MaxNumOfSaveBackups
type = int
default =
cli = Yes
inASA = Yes
inASE = Yes


Set the max number of backup to keeps in the save folder. Whenever a new backup is created, the oldest ones will be deleted. Since such backups take place every 2 hours and they are uncompressed files, it is suggested to use more flexible third party solutions, especially with bigger saves.<br/>'''Unofficial admins running [[2023_official_server_save_files|Official 2023 Server saves]] may want to set this to 0 when using other backup mechanisms.'''
}}