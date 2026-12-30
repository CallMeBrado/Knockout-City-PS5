; Knockout City (Private Server Edition) for its own title, PPSA94050.
; The game's files are outside the app, reached through Wine's Z: drive (the console's /).
[application]
id = knockout-city
name = Knockout City
executable = Z:\mnt\ext1\KnockoutCity\game\KnockoutCity.exe
working_directory = Z:\mnt\ext1\KnockoutCity\game
arguments = @ARGUMENTS@
dll_overrides = vulkan-1=b;d3d8,d3d9,d3d10core,d3d11,dxgi=n
prefix = knockout-city
runtime = wine-wow64
architecture = pe64
graphics = dxvk

[display]
; The largest size the game can pick; it is offered the usual smaller ones too.
desktop = 3840x2160
scaling = fit
; The counter in the corner, drawn by layer/vulkan-1.c.
show_fps = true

[input]
mode = xinput

[debug]
winedebug = err+all,fixme-all

[runtime]
; The game keeps a worker busy per CPU: let its threads take turns, and honour its raised priorities.
thread_scheduling = true
