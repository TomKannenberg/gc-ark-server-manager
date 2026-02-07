LogChatMessages

name = LogChatMessages
type = boolean
default = False
cli = No
inASA = Unknown
inASE = Yes
If <code>True</code>, enables advanced chat logging. Chat logs will be saved in <code>ShooterGame/Saved/Logs/ChatLogs/<SessionName>/</code> in json format. Disabled on official. The file will be split according to <code>ChatLogFileSplitIntervalSeconds</code> value and flushed every <code>ChatLogFlushIntervalSeconds</code> seconds value. '''Note:''' <code><SessionName></code> will be written without spaces. Undocumented by Wildcard.
