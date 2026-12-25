# RmlUi's SDL_GPU renderer

`RmlUi_Renderer_SDL_GPU.cpp`, `RmlUi_Renderer_SDL_GPU.h` and
`ShadersCompiledSPV.h` (its shaders, compiled for Vulkan, Metal and Direct3D 12)
from RmlUi 6.3's `Backends/` folder (https://github.com/mikke89/RmlUi, MIT,
`LICENSE.txt`). Changed here: images load as BMP through SDL itself instead of
through SDL_image (the menu loads none), and the shaders' include path.

Changed for spikeout-recomp:

- Smooth edges: RmlUi's shapes (round corners, borders) are triangles, whose edges came out in steps. With `smooth` in
  `BeginFrame` they are drawn into a layer with 4 samples a pixel, which is then laid over the window's picture. A GPU
  that can't is drawn straight to the window, as before.
