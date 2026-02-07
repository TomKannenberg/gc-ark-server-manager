MaxFallSpeedMultiplier

name = MaxFallSpeedMultiplier
type = float
default =
cli = No
inASA = Yes
inASE = Yes


Defines the falling speed multiplier at which players starts taking fall damage. The falling speed is based on the time players spent in the air while having a negated Z axis velocity meaning that the higher this setting is, the longer players can fall without taking fall damage. For example, having it set to <code>0.1</code> means players will no longer survive a regular jump while having it set very high such as to <code>100.0</code> means players will survive a fall from the sky limit, etc. This setting doesn't affect the gravity scale of the players so there won't be any physics difference to the character movements.