-UseDynamicConfig

name = -UseDynamicConfig
type = bool
default =
cli = Yes
inASA = Yes
inASE = Yes


Enables the use of the dynamic config, if you don't provide a <code>CustomDynamicConfigUrl</code> the server will use the default dynamic config for that platform (the one used on official server). '''Note:''' unless you force an immediate update using the [[Console Commands#ForceUpdateDynamicConfig|ForceUpdateDynamicConfig]] command, the configuration is checked every time the world is (auto)saved. When you want to "undo" the config you should be changing it back to whatever your default is, so it can be read from the updated config and thus applied. Omitting any lines will not update those options.