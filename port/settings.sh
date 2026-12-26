# Settings of the graphics layer (kes); the engine's own are in data/quality.txt.
#export KES_SWAP=1        # A and B, X and Y change places: if use is on the button you did not expect (also in the game: Settings, Gameplay)
#export KES_STRETCH=1     # fill the screen even if the size in data/quality.txt has another shape (black bars otherwise)
#export KES_FPS=60        # pictures a second: 30, 40 or 60 (without this line: 40, and 30 where the handheld cannot come near that)
#export KES_AA=0          # no smooth edges; 4: always, also where there is no time for them (without this line: where there is)
#export KES_SIZE=100      # the world's width and height in percent of the picture's, 40 to 100 (without this line: 100 where there is time)
#export KES_LEAST=50      # the smallest that may become when there is no time (without this line: 70)
#export KES_UI=150        # the size of menus, compass and subtitles in percent: 100 as on a Vita, up to 250 (without this line: as large as fits)
#export KES_AHEAD=0       # do not build shaders ahead in the background
#export KES_ROTATE=90     # turn the picture clockwise: 0, 90, 180, 270 (a screen that stands upright gets 90)
#export KES_DISPLAY=1     # the second screen of a handheld with two
#export KES_STICKS=0      # play without sticks (1: with the left one only, 2: with both): D-pad walks, L1 + letters look around
#export KES_TRILINEAR=0   # cheaper texture filter
#export KES_WINDOW=fbdev  # straight on Mali's framebuffer driver instead of a window of SDL's
#export KES_COPY=1        # copy memory to the graphics driver (0: share it; without this line: what suits the driver)
#export KES_STATS=120     # a line of numbers in log.txt every 120 frames
#export KES_SLOW=45       # a line for every picture that took longer than 45 ms
