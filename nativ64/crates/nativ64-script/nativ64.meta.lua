---@meta
-- Definitions for editor suggestions. Generated from the library of nativ64-script.
-- Do not edit: run the test `definitions_file_is_current` with NATIV64_UPDATE_DEFINITIONS=1.

---Run a function in a new thread. It runs until it ends or calls Wait.
---@param fn function
function CreateThread(fn) end

---Pause the thread for the given game milliseconds. Only inside a script or a thread.
---@param ms integer
function Wait(ms) end

---The game timer in milliseconds. It is the clock of the title, not wall time.
---@return integer
function GetGameTimer() end

---Run `fn` after the end of the script, in reverse order of the calls.
---`need` is nil, "player" or an entity.
---@param fn function
---@param need? any
function defer(fn, need) end

---Show lines over the game for `seconds` (default 3, at most 30), in place of earlier ones. A
---newline starts a new line; at most 12 lines of 80 characters. Without the vkx renderer the text
---goes to the log.
---@param text string
---@param seconds? number
function notice(text, seconds) end

---The start values of the script: from the Cheats page, or `--script-arg KEY=VALUE` of the
---launcher. A value that reads as a number is a number. Empty without start values.
---@type table
args = {}

---Call a native by its id. The call gets no undo entry.
---@param id integer
---@param ... any
---@return any ...
function native(id, ...) end

---A vector of three numbers. Supports +, -, * by a number and # for the length.
---@param x number
---@param y number
---@param z number
---@return vector3
function vector3(x, y, z) end

---@class vector3
---@field x number
---@field y number
---@field z number

---@class camera
camera = {}

---camera.create{ at = vector3, rot = vector3 or look = vector3, fov = degrees,
---               type = "NAME", focus = true|false, focus_distance = metres }
---Create a hidden camera. `rot` is (pitch, roll, heading) in degrees, see camera.ROTATION.
---`look` is a point to aim at. `fov` is 1 to 130. `focus = false` turns the streaming focus off.
---The camera does not render until `show`.
---@param spec any
function camera.create(spec) end

---camera.path{ { at = vector3, look = vector3 or rot = vector3, fov = degrees }, ... }
---Build a smooth path through at least two points. Every point has `look`, or every point has
---`rot`. `fov` is optional. A point without fov keeps the value of the point before it.
---@param points any
function camera.path(points) end

---camera.save_point(cam): append the position, rotation and field of view of `cam` to the file
---camera-points.ini beside the bookmarks of the game. Return the number of the point. The end
---of the script does not remove it.
---@param cam any
function camera.save_point(cam) end

---camera.points(): the saved points as a list of { id =, at = vector3, rot = vector3, fov = }.
---`rot` is (pitch, roll, heading) in degrees. `fov` is in degrees, or nil. The list fits
---camera.path: camera.path(camera.points()):play{ seconds = 20 }.
function camera.points() end

---camera.remove_point(id): remove the saved point with this number.
---@param id any
function camera.remove_point(id) end

---@class Camera
Camera = {}

---Camera:move(pos): place the camera and return it. The streaming focus follows a far camera.
---@param pos any
function Camera:move(pos) end

---Camera:turn(rot): set the rotation (pitch, roll, heading) in degrees and return the camera.
---@param rot any
function Camera:turn(rot) end

---Camera:look_at(point): aim at a point with roll 0 and return the camera.
---@param point any
function Camera:look_at(point) end

---Camera:fov([degrees]): set the field of view (1 to 130) and return the camera.
---Without a value, return the last set value.
---@param deg any
function Camera:fov(deg) end

---Camera:position(): the last position (vector3).
function Camera:position() end

---Camera:rotation(): the last rotation (pitch, roll, heading) in degrees.
function Camera:rotation() end

---Camera:is_shown(): true while this camera renders.
function Camera:is_shown() end

---Camera:is_destroyed(): true after destroy.
function Camera:is_destroyed() end

---Camera:show([ease_ms]): render this camera. `ease_ms` is the blend time from the game camera
---(default 0).
---@param ease_ms any
function Camera:show(ease_ms) end

---Camera:hide([ease_ms]): hand the view back to the game camera and release the streaming
---focus. `ease_ms` is the blend time (default 0).
---@param ease_ms any
function Camera:hide(ease_ms) end

---Camera:destroy(): remove the camera. A shown camera is hidden first.
function Camera:destroy() end

---@class Path
Path = {}

---Path:length(): the length of the curve in metres.
function Path:length() end

---Path:sample(fraction): the pose at a fraction from 0 to 1 of the length, as a table
---{ at = vector3, look = vector3 or rot = vector3, fov = number or nil }.
---@param fraction any
function Path:sample(fraction) end

---Path:play{ seconds, easing, camera, ease_ms, wait }
---Play the path on a camera.
---  seconds   how long the path takes in game time (required)
---  easing    "linear" (constant speed, default) or "smooth" (slow start and end)
---  camera    a camera from camera.create. Without it, the path makes a camera, shows it
---            and, at the end, hides and destroys it.
---  ease_ms   blend time of the show and hide of that own camera (default 0)
---  wait      true (default): wait in the calling thread until the end.
---            false: play in a new thread and return at once.
---Returns a run with stop(), is_playing() and wait().
---The position follows the game time since the start. A missed frame skips along the path and
---a pause of the game time stops the camera. Neither causes a jump.
---The path moves the camera only in a script tick. A frame has no tick when no script of the title
---calls the native that the tick uses. In such a frame the camera keeps its last pose.
---@param o any
function Path:play(o) end

---@class Run
Run = {}

---Run:stop(): end the playback at the next frame.
function Run:stop() end

---Run:is_playing(): true until the playback has ended.
function Run:is_playing() end

---Run:wait(): wait in the calling thread until the path has ended.
function Run:wait() end

---@class world
world = {}

---world.time(hour, minute [, { freeze = true }]): set the time of day. Hour is 0 to 23, minute
---is 0 to 59. With freeze the clock stands still after the set, until world.release_time() or
---the end of the script. The date does not change.
---world.time(): return the hour and the minute.
---@param hour any
---@param minute any
---@param options any
function world.time(hour, minute, options) end

---world.freeze_time(): stop the clock at the current time.
function world.freeze_time() end

---world.release_time(): let the clock run again.
function world.release_time() end

---world.weather(name) forces a weather: "sunny", "clear", "cloudy", "overcast", "rain" or "fog".
---world.weather("live") returns to the title's weather schedule. An unknown name raises an
---error that lists the allowed names.
---world.weather(name, { seconds = 20 }) starts a blend to the weather and returns at once. The
---blend takes `seconds` of game time, up to 3600. A later call replaces a running blend.
---@param name any
---@param options any
function world.weather(name, options) end

---world.traffic(factor): scale the people and the vehicles, from 0 (none) to 1 (normal).
---world.traffic{ people = 2, vehicles = 1 } sets the two factors apart. The people go up to 2.
---world.traffic(nil) ends it.
---A vehicle factor of 0 stops new random vehicles. Vehicles on the road stay until the title
---removes them. For an empty street, set the factor before a teleport.
---@param factors any
function world.traffic(factors) end

---@class player
player = {}

---player.position(): the position of the player, or of its vehicle, as a vector3.
function player.position() end

---player.heading(): the heading in degrees from 0 up to 360.
function player.heading() end

---player.waypoint(): the waypoint of the map as a vector3, or nil when no waypoint is set.
---The z is the height of the map marker, not a ground height. A teleport to it can end in the
---air or under the ground.
function player.waypoint() end

---player.ground(at): the height of the first ground below the vector3 `at`, or nil when the title
---finds none. The title knows only the ground of loaded places.
---@param at any
function player.ground(at) end

---player.places(): the bookmarks of the Cheats page, as a list of { id =, at =, heading = }.
---`at` is a vector3. `heading` is in degrees, or nil when the bookmark has none.
---player.teleport(p.at, p.heading) moves the player to a bookmark p.
function player.places() end

---player.teleport(place [, heading [, options]]): move the player and wait until the title
---reports the place as loaded. Return the position after the load. Call it in a script or a
---thread, because it waits.
---`place` is a vector3 or { x =, y =, z =, heading = }. Without a heading the player keeps its
---heading. Options:
---  timeout_ms  the longest wait for the load (default 60000)
---  settle_ms   the time that the loaded check must stay true (default 1000)
---  tolerance   the largest distance in metres between the place and the player after the load
---              (default 3)
---  stay        true: the player stays at the place after the script (default false: the engine
---              moves the player back). A teleport without `stay` before it is still undone.
---@param place any
---@param heading any
---@param options any
function player.teleport(place, heading, options) end

---player.look(heading [, pitch]): turn the gameplay camera once to a world heading in degrees.
---The pitch is -90 (down) to 90 (up) and is 0 without a value. The player can turn the view
---again. The engine does not undo the turn.
---@param heading any
---@param pitch any
function player.look(heading, pitch) end

---player.turn(degrees, seconds): turn the gameplay camera by `degrees` at a constant rate in
---game time, and return after `seconds`. A positive value turns right (clockwise seen from
---above). The turn starts level at the heading of the player. Call it in a script or a thread,
---because it waits. The camera moves in each script tick. A frame without a tick shows no move.
---@param degrees any
---@param seconds any
function player.turn(degrees, seconds) end

---player.freeze(on): hold the player in place. The engine releases the player at the end of the
---script. `on` is true by default.
---@param on any
function player.freeze(on) end

---player.hide(on): make the player invisible. The engine shows the player at the end of the
---script. `on` is true by default.
---@param on any
function player.hide(on) end

---@class input
input = {}

---input.grab(on): take the input from the title (true) or give it back (false).
---@param on any
function input.grab(on) end

---input.read(): the input of this tick as a table:
---  left, right     the pad's sticks, { x =, y = } from -1 to 1, x right and y up
---  left_trigger, right_trigger   the pad's triggers from 0 to 1
---  mouse           the mouse motion since the last call in device counts, { x =, y = },
---                  x right and y down. The mouse moves only while the window has captured it.
---  wheel           the mouse wheel notches since the last call, positive away from the player
---All values are 0 without a grab.
function input.read() end

---input.inverted(): the look settings of the player in the title, as a table
---{ stick = { x =, y = }, mouse = { x =, y = } }. true: the axis is inverted. x is left and
---right, y is up and down.
function input.inverted() end

---input.down(name): true while the key or pad button is held. A key name is the place on a US
---keyboard: "W", "SPACE", "LCTRL", "LSHIFT", "ESC", "MOUSE1". A pad button is "pad." and A, B,
---X, Y, LeftShoulder, RightShoulder, LeftStick, RightStick, Menu, View, Up, Down, Left, Right.
---@param name any
function input.down(name) end

---input.pressed(name): true when the key or pad button was pressed since the last tick, also
---for a press shorter than a tick.
---@param name any
function input.pressed(name) end

---input.device(): the device that the player used last, "pad" or "keys" (keyboard or mouse),
---or nil when the player has used neither yet. It needs no grab.
function input.device() end

---@class road
road = {}

---road.node(at [, n]): the n-th closest road node to `at` (1, the default, is the closest), as
---{ at = vector3, heading = degrees }, or nil and the reason when no node is loaded there.
---`at` is on the road surface. `heading` is the heading of the node's road, one of its two ways.
---@param at any
---@param n any
function road.node(at, n) end

---road.path{ from = vector3, heading =, length =, step =, height =, pitch =, turn = }
---A list of points along the roads, from the road node closest to `from`, ready for
---camera.path: { { at = vector3, rot = vector3(pitch, 0, heading) }, ... }. `heading` (degrees)
---picks the start: the closest node whose lane drives within START_ALIGN of it; without it, the
---closest node. The path drives with the traffic: it keeps the lane of a node heading and never
---takes the opposite carriageway, and it turns only where another road crosses within one step. At a crossing the path
---turns as `turn` says: "alternate" turns left, then right at the next crossing. The same start
---gives the same path. The path ends early where no node ahead is loaded or the road ends.
---Returns the points and the metres of road, or nil and the reason.
---@param o any
function road.path(o) end

---road.loop{ at = vector3, radius =, min_length =, max_length =, min_turns = }
---A closed loop around a block near `at`, in the drive direction of the lanes: a list of vector3
---on the road. The loop nearest to `at` wins, then the shortest. The same place gives the same
---loop. The title knows only the roads near the player: move the player there first. Call it in a
---script or a thread, because it takes several seconds.
---Returns the points and the metres of road, or nil and the reason.
---@param o any
function road.loop(o) end

---road.lap(points [, options]): a drive around the closed loop `points`, for example of road.loop.
---It slows down before a corner and speeds up after it. The view follows the road, sweeps to both
---sides and turns once around on the straightest part. Call it in a script or a thread, because it
---takes several ticks. Options, with the defaults in road.lap_defaults: speed and accel and
---side_accel (m/s, m/s2), height (metres above the road), pitch and sweep (degrees), sweeps (per
---lap), look_ahead and turn_seconds (seconds).
---Returns a lap with the fields `seconds` and `length` (metres) and the method pose.
---@param points any
---@param options any
function road.lap(points, options) end

---@class Lap
Lap = {}

---Lap:pose(seconds): the position and the rotation of the camera at this time of the drive, for
---Camera:move and Camera:turn. The drive starts again after each lap, without a jump.
---@param seconds any
function Lap:pose(seconds) end

---@class bench
bench = {}

---bench.measure(name, seconds_or_function): measure one section in wall time. `what` is a
---number of seconds (above 0, at most 3600) or a function. Sections do not nest. `name` has 1 to
---40 letters, digits, - or _, and is used once per run.
---@param name any
---@param what any
function bench.measure(name, what) end

---bench.shot(name): ask the launcher for a picture and wait until it is taken. It is an error
---inside a section. `name` follows the rules of bench.measure and is used once per run.
---@param name any
function bench.shot(name) end

---bench.settle([timeout_seconds]): wait until the script ticks run at a steady rate, for
---example after player.teleport. Return the seconds of the wait. Raise an error after
---timeout_seconds (default 60, at most 3600).
---A script tick does not run in every frame of the title. The check uses the tick rate, not the
---frame rate. A steady rate does not show that all models and textures of the place are in
---memory.
---@param timeout any
function bench.settle(timeout) end

---bench.note(text): add a line to the notes of the report.
---@param text any
function bench.note(text) end
