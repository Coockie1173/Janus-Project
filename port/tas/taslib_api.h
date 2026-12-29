//what the game and TASLib (the private library, loaded at run time) hand each other
//plain C so the library can be built apart and swapped without rebuilding the game
//bump GE_TAS_API_VERSION when a struct changes, only add fields at the end
//
//the game only offers hooks and primitives here, what the library does with them is its own
#ifndef GE_TASLIB_API_H
#define GE_TASLIB_API_H
#include <stdint.h>

#define GE_TAS_API_VERSION 21

#ifdef _WIN32
#define GE_TAS_EXPORT __declspec(dllexport)
#else
#define GE_TAS_EXPORT __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

//the classic controller as it is held: KPAD's classic bits, sticks -1..1, triggers 0..1, and
//the port's own keys in extra (bit 0 sprint, bits 2..4 weapon slots 1..3, bit 5 jump)
typedef struct GeTasPad
{
	uint32_t buttons;
	float lx, ly, rx, ry, lt, rt;
	uint32_t extra; //api 2
} GeTasPad;

//the local player's look as the mouse turns it: the mode, where its two floats are and their limits
//view: the player's yaw (radians, growing right) and the view's pitch (radians, down positive)
//aim: inside a cutscene's or a vehicle's view, the aim's yaw and pitch
enum { GE_LOOK_NONE = 0, GE_LOOK_VIEW = 1, GE_LOOK_AIM = 2 };
typedef struct GeLookInfo
{
	int32_t mode;
	uint32_t controller; //the local controller
	uint32_t yawAddr, pitchAddr; //floats in guest memory
	float pitchMin, pitchMax, yawMin, yawMax; //radians, the yaw's unbounded (+-inf) for the view
	float radPerPixel; //what a pixel of mouse turns here with the mouse settings (sensitivity, aim)
} GeLookInfo;

//the local player's bunnyhop (For Fun) as its last step left it: the speed is the hop's while active,
//in the air the stick adds speed along itself, quake's air accelerate: the speed along the stick's
//direction up to min(wishSpeed * stick, airCap), at most airAccel * wishSpeed * stick * dt a step
typedef struct GeMoveInfo
{
	int32_t active, inAir;
	float velX, velZ; //metres a second, x and z (a yaw's forward is (sin yaw, cos yaw))
	float airCap, airAccel, wishSpeed, maxSpeed;
	float deadZone; //a stick under this adds nothing
	float dt; //the last step, seconds
} GeMoveInfo;

//a line of text over the picture. x, y are the window's pixels from the corner the anchor names, so a
//line can sit against any edge whatever the window's size (a watermark in a corner)
//GE_ANCHOR_TIMER sits the line above the game's mission timer (right-aligned to it); x and y are the
//pixels left of the timer's right edge and above its top. off a mission (no timer) it falls back to top centre
//GE_ANCHOR_VIEW (api 8): x and y are a place on the game's picture, -1 to 1 across and up (a point the view's clip
//matrix put there), the text centred on it
enum { GE_ANCHOR_TL = 0, GE_ANCHOR_TR = 1, GE_ANCHOR_BL = 2, GE_ANCHOR_BR = 3, GE_ANCHOR_TC = 4, GE_ANCHOR_TIMER = 5, GE_ANCHOR_VIEW = 6 }; //api 7
typedef struct GeTasText
{
	float x, y;
	uint32_t rgba; //0xRRGGBBAA
	float scale; //1 the overlay's font
	const char* text;
	uint32_t anchor; //api 7: GE_ANCHOR_*, the corner x and y count from (0 top left, as before)
} GeTasText;

//api 8: the local player's bullets as they happen, on the game's thread
//fired: it leaves the gun (x y z where, v its velocity in metres a second), a shotgun's pellets each a bullet after
//impact: it lands on the world (x y z where); contact: on a thing (x y z where, thing the entity; a guard's: flags
//GE_SHOT_GUARD and the contact's own, bit 0 the head, before and after the guard's health as it's met)
//hurt: a guard takes it (thing the guard, before and after its health, flags the hit's: bit 0 the head)
enum { GE_SHOT_FIRED = 0, GE_SHOT_IMPACT = 1, GE_SHOT_CONTACT = 2, GE_SHOT_HURT = 3 };
#define GE_SHOT_GUARD 0x80000000u
typedef struct GeTasShot
{
	int32_t kind;
	float x, y, z;
	float vx, vy, vz;
	uint32_t thing;
	float before, after;
	uint32_t flags;
} GeTasShot;

//api 13: the level as the game collides with it
//a triangle's corner: three in a row a triangle, coloured by what it is (floors green, walls grey, ceilings red, props orange,
//what moves blue, people purple) and lit
typedef struct GeMeshVertex
{
	float x, y, z;
	uint8_t r, g, b, a;
} GeMeshVertex;
//api 18: one of what moves
typedef struct GeMovingItem
{
	uint32_t item, first, count; //its corners in MovingMesh's
	float x, y, z, reach2; //the ball the game has round it: a body touches it only while its own ball's middle is nearer than the two radii, squared and
	//added up. it stays where the item is, a door that's gone far enough up isn't there for a body any more
} GeMovingItem;
//api 19: over 30 frames a second a body that's pushed at something and gets nowhere takes the console's steps (port/engine/body.cpp):
//it's held where it is while a 30th of a second's moves add up, and takes them as one
typedef struct GeBodyHeld
{
	float x, y, z, time; //what has added up, metres and seconds
	int32_t moved, failed; //steps in a row that got somewhere, and that didn't
} GeBodyHeld;
//api 21: a stretch of LevelMesh's and where the game has it for a body: only while the body's middle is in one of those zones
typedef struct GeMeshZones
{
	uint32_t first, count, map; //its corners, the map in the world's list
	uint32_t zones[8]; //a bit each, of the 256 a map can have
} GeMeshZones;
//what a body may touch that isn't the level (a door, a crate, a barrier), people, and what's there to be shot but not touched (panes,
//bottles). each once
enum { GE_THING_SOLID = 0, GE_THING_PERSON = 1, GE_THING_LOOSE = 2 };
typedef struct GeThing
{
	uint32_t item;
	int32_t kind;
	float x, y, z;
} GeThing;
//an edge of the level's a player vaults over or climbs, from a to b: taken towards (dz, 0, -dx), flags the level file's
typedef struct GeEdge
{
	float a[3], b[3];
	uint32_t flags; //1 a vault, 2 a long one, 0x90 a climb
} GeEdge;

//what the game offers the library
typedef struct GeTasHost
{
	uint32_t apiVersion;
	uint32_t size; //sizeof(GeTasHost) on the game's side
	const char* gameVersion;
	void (*Log)(const char* text);
	uint8_t (*Read8)(uint32_t addr);
	uint16_t (*Read16)(uint32_t addr);
	uint32_t (*Read32)(uint32_t addr);
	void (*Write8)(uint32_t addr, uint8_t v);
	void (*Write16)(uint32_t addr, uint16_t v);
	void (*Write32)(uint32_t addr, uint32_t v);
	int (*ValidAddr)(uint32_t addr);
	uint32_t (*FrameCount)(void);
	int (*InPlay)(void);

	//api 2
	int (*Deterministic)(void); //the runtime's deterministic mode is on (asked for by the early export)
	const uint8_t* (*Memory)(uint32_t addr, uint32_t size); //guest memory to read, null outside MEM1/MEM2
	uint32_t (*Mem2Size)(void);
	//saved states, only from inside Boundary. Save hands back a buffer of the host's (FreeState it),
	//Load puts one back and says why not in err when it can't (0)
	int (*SaveState)(void** data, uint32_t* size);
	void (*FreeState)(void* data);
	int (*LoadState)(const void* data, uint32_t size, char* err, uint32_t errSize);
	void (*Sleep)(uint32_t ms); //the window keeps drawing meanwhile
	void (*SetUnpaced)(int on); //deterministic mode: the guest's clock runs as fast as the host can
	void (*SetFixedRate)(uint32_t fps); //the engine's rate held at fps, 30..1000; 0 the game's limiter
	void (*SetFramesAsDrawn)(int on); //each frame shown as it's drawn, not at VI's retrace
	void (*SetPresence)(uint32_t mask); //the channels holding a controller (bit a channel), ~0 the host's pads
	void (*SetMouseTaken)(int on); //the mouse turns nothing and works no menu by itself: the library takes it
	void (*TakeMouse)(float* dx, float* dy); //the mouse's motion since last taken, pixels (inverted as the settings say)
	int (*MouseCaptured)(void); //the cursor is the game's (in play, no menu over it)
	int (*Look)(GeLookInfo* info); //the local player's look now, 0 (mode NONE) when there's none
	void (*ViewTurned)(float dx); //the view was turned by dx radians (the aim snap lets go of a turning view)
	void (*ShowText)(const GeTasText* lines, uint32_t count); //replaces what was shown, from any thread
	void (*Say)(const char* text); //a line at the top for a moment (the settings menu's)
	uint32_t (*Settings)(char* out, uint32_t size); //"id=value\n" for every setting of the menu, the length (out may be short)
	int (*ApplySetting)(const char* id, const char* value);
	const char* (*ExeDir)(void);
	int (*KeyDown)(const char* name); //SDL's name of a key: held now

	//api 3: a page of the settings menu (F1) of the library's own, made in init (before the menu is first shown)
	int (*MenuPage)(const char* title, const char* about); //its number for the rows, -1 without a menu
	//a row: value (null for a row only selected, its text the library's until the next call), adjust (left -1, right +1), select (Enter); any may be null.
	//they're called on the renderer's thread
	void (*MenuRow)(int page, const char* label, const char* hint, const char* (*value)(void* user), void (*adjust)(void* user, int dir),
		void (*select)(void* user), void* user);
	//a key chosen on the page (kept in the launcher's file as LAUNCH_KEY_<ID>), otherwise until one is chosen
	void (*MenuKey)(int page, const char* id, const char* label, const char* hint, const char* otherwise);
	uint32_t (*MenuKeyName)(const char* id, char* out, uint32_t size); //the key chosen on that row ("" none), its length
	int (*MenuOpen)(void); //the settings menu or the overlay is up (keys are its then, not the library's)

	//api 4: the guest's clock against the host's, 1 real time, 0.5 half as fast (1/64..64); the sound follows
	void (*SetSpeed)(double speed);

	//api 5: 0 with bunnyhopping off or no local player hopping
	int (*Movement)(GeMoveInfo* info);

	//api 6: a setting of the Cheats page (a tool, not part of play): the value that turns it off ("" one
	//with none of its own), null for a setting that isn't one
	const char* (*CheatOff)(const char* id);
	//the window as shown (the game's overlays, and the library's lines unless it hides them) and its sound into a video file (ffmpeg),
	//w x h at fps, timed by the game's time less what a skip jumped. needs a window; 0 and why in err when it can't.
	//both from the game's thread, Stop finishes the file before it returns
	int (*StartVideo)(const char* path, uint32_t w, uint32_t h, uint32_t fps, char* err, uint32_t errSize);
	void (*StopVideo)(void);

	//api 8: the clip matrix of the local player's view as last drawn (16 floats, a row vector (x y z 1) times it), 0 none yet
	int (*ViewClip)(float* m);
	//quiet: the frames run unseen and unheard, the window keeps the picture it shows and the sound is silent.
	//let go, the pictures the game shows are put back as they were when it was taken (none of the quiet ones):
	//let go after loading back a state saved before it, then the frames drawn after
	void (*SetQuiet)(int on);

	//api 9: a window of the library's own beside the game's, drawn with the game's Dear ImGui (the library
	//builds the same sources in and draws into the window's context, with these allocators, from DrawUi)
	uint32_t (*UiVersion)(void); //IMGUI_VERSION_NUM the game was built with, 0 none
	void* (*UiContext)(void); //the window's ImGuiContext, inside DrawUi
	void (*UiAllocators)(void** alloc, void** free, void** user); //ImGui's, to share its heap
	//0 no window. 1 the window is up and the cursor is free (the game takes no mouse). 2 the window is up,
	//the game takes the mouse while its own window has the focus. DrawUi comes every frame while it's up
	void (*SetUiOpen)(int mode);
	int (*UiClosed)(void); //the window was closed with its own close button: 1, once
	void (*UiPlace)(int x, int y, int w, int h); //where it opens next (before SetUiOpen); x or y INT_MIN, w or h 0: the system's
	int (*UiWhere)(int* xywh); //where it is now (x, y, w, h), 0 when it isn't up

	//api 10: the NAND, the host folder the game's saves are in. SetNandRoot only from init, before the game
	//has opened anything in it: from then on the game's NAND is that folder
	const char* (*NandRoot)(void);
	void (*SetNandRoot)(const char* dir);
	const char* (*SaveDir)(void); //the game's own save folder inside the NAND ("/title/00010000/534a4245/data")

	//api 12: the cursor over the game's picture now, -1..1 across and down (the Wii Remote's pointer as the
	//game takes it with motion controls), 0 when it isn't over the picture (x, y the last place then)
	int (*Pointer)(float* x, float* y);

	//api 13: only from inside Boundary. those marked * run the game's own code: its stack, some caches and (deterministic)
	//its clock move, so take a state before and load it back after
	float (*Trace)(const float* from, const float* way); //* the first hit of the level along way from from, 0..1 of it, negative none
	int (*TraceThing)(uint32_t item, const float* from, const float* to); //* a thing of Things between two points
	uint32_t (*Things)(GeThing* out, uint32_t max); //those there now, how many (written: max at most)
	uint32_t (*Edges)(const float* at, float radius, GeEdge* out, uint32_t max); //* the edges near a point
	uint32_t (*LevelMesh)(const GeMeshVertex** out); //the loaded level's triangles, how many vertices (the host's, until the next call)
	uint32_t (*MovingMesh)(const GeMeshVertex** out); //* the same of what moves, and people
	uint32_t (*LevelSignature)(void); //changes when a part of the level is loaded or dropped
	//a second window of the library's own, as api 9's is: a context of its own, DrawWindow draws it
	void (*WindowOpen)(int mode, const char* title); //SetUiOpen's modes
	void* (*WindowContext)(void);
	int (*WindowClosed)(void);
	void (*WindowPlace)(int x, int y, int w, int h);
	int (*WindowWhere)(int* xywh);
	void (*WindowPicture)(const uint32_t* rgba, int w, int h); //inside DrawWindow: a picture (bytes r g b a), ImTextureID 2 in that window from then on

	//api 14: a file of the game's by its hash (a level's mt_ file, a map it loads), whole, as the game gets it now: the
	//installed modpack's or the disc's. how many bytes, 0 none (the host's, until the next call)
	uint32_t (*GameFile)(uint32_t hash, const uint8_t** out);

	//api 15: a person's head as bullets meet it now (the sphere the game takes for it, in the world): 1 when it has one.
	//only from inside Boundary, it runs the game's code (*, as api 13's)
	int (*Head)(uint32_t item, float* at, float* radius);

	//api 16: the local player's view drawn turned from where they look (radians, the yaw to the right, the pitch down), until
	//the next call: the picture only, the game itself goes on with the real one. 0 0 as they look
	void (*TurnDrawnView)(float yaw, float pitch);

	//api 17: the picture drawn from anywhere in the level until the next call (eye and look three floats each, the world's; fov
	//degrees from the picture's lower edge to its upper one, roll radians), without the hud. body 1: the player's own body is
	//in it, 0: their arms, as in first person. the picture only, like TurnDrawnView, which it goes before. eye null: the player's view
	void (*SetDrawnCamera)(const float* eye, const float* look, float fov, float roll, int body);

	//api 18: whose the last MovingMesh's triangles are, how many items (the host's, until the next MovingMesh). people aren't among them
	uint32_t (*MovingItems)(const GeMovingItem** out);

	//api 19: how the local player's body is being moved. 0: a step a frame
	int (*BodyHeld)(GeBodyHeld* out);

	//api 20: MenuRow drawn as a slider: at is where its knob is (0..1), slide the knob dragged there by the mouse
	void (*MenuSlider)(int page, const char* label, const char* hint, const char* (*value)(void* user), void (*adjust)(void* user, int dir),
		void (*select)(void* user), float (*at)(void* user), void (*slide)(void* user, float to), void* user);

	//api 21: the zones of the last LevelMesh's triangles, how many stretches (the host's, until the next LevelMesh)
	uint32_t (*LevelZones)(const GeMeshZones** out);
} GeTasHost;

//what the library gives back, any callback can be null
typedef struct GeTasLib
{
	uint32_t apiVersion;
	uint32_t size; //sizeof(GeTasLib) on the library's side
	const char* name;
	void (*Frame)(uint32_t frame); //once a game frame, on the game's thread
	void (*Pad)(int chan, GeTasPad* pad); //last say over the pad, after every other filter
	void (*Shutdown)(void);

	//api 2
	void (*Boundary)(void); //between two frames on the game's thread, before anything of the next: states, Sleep
	int (*Input)(int chan, GeTasPad* pad); //the raw pad (host keys, wheel, a gamepad) before the port's rules: 1 when the library's replaces it
	void (*ControllerUpdate)(uint32_t controller); //the local controller's update starts, on the game's thread
	int (*Key)(const char* name, int down, int repeat, int mods); //a window's key (renderer's thread): 1 when it's the library's; mods bit 0 shift, 1 ctrl, 2 alt

	//api 8
	void (*Shot)(const GeTasShot* shot); //the local player's bullet: fired, landed, a guard hurt (game's thread)

	//api 9
	void (*DrawUi)(void); //the library's window's frame, its ImGui context current (renderer's thread), while it's up

	//api 11
	int (*Steering)(void); //1 while the library may have a hand in play: best times aren't kept (game's thread)

	//api 12: the Wii Remote's pointer as the game reads it (motion controls on), after the pad's Input: 1 when the
	//library's replaces it. x, y -1..1 across and down, valid 0 for a Remote pointing off the screen (game's thread)
	int (*Pointer)(int chan, float* x, float* y, int* valid);

	//api 13
	void (*DrawWindow)(void); //DrawUi for the second window
} GeTasLib;

//the one export, null when the library doesn't want to run
typedef const GeTasLib* (*GeTasInitFn)(const GeTasHost* host);
#define GE_TAS_INIT_NAME "ge_taslib_init"

//optional, asked before the runtime starts (nothing else of the game is up yet): what it needs from
//the start. bit 0: the runtime's deterministic mode
typedef uint32_t (*GeTasEarlyFn)(void);
#define GE_TAS_EARLY_NAME "ge_taslib_early"
#define GE_TAS_EARLY_DETERMINISTIC 1u

#ifdef __cplusplus
}
#endif
#endif
