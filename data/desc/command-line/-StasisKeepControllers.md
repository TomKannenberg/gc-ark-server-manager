-StasisKeepControllers

name = -StasisKeepControllers
type = bool
default =
cli = Yes
inASA = Yes
inASE = Yes


If enabled, the server will keep Unreal Engine actors (e.g.: creatures) AI controller objects in memory when actors go in stasis. This favours performance when a portion of a map is rendered by a player and actors go out of stasis. However, especially on large maps, it will result in higher memory usage even with few or no players.