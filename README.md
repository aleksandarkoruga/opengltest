# OpenGLTest

Author: Aleksandar Koruga

OpenGL render engine for supercollider.

Audio goes into a fragment shader, the shader renders into a texture and a window, and the pixels of the texture
come back as four audio signals (red, green, blue, alpha). The shader sees its own last two frames, so it can be a
simulation: the default one is a wave equation, i.e. a reverb you can watch.

Check either c++ code or sc files for details. There is a compiled version at
https://github.com/aleksandarkoruga/public-extensions/tree/main/OpenGLTest, but it is older: Windows only, and
with fewer arguments than described here.

TODO: 
- specify vertex array from buffer
- camera control - position, lookat
  
- Buffer variations of plugin ->              Audio in - Buffer out | Buffer In - Buffer Out | Buffer In - Audio Out
- Maybe add visualizer only possibility?      Audio In - No out | Buffer In - No Out
- compute shaders

### Usage

    (
    a = {
        var input = SinOsc.ar(\freq.kr(50)) * 0.5;
        var out = OpenGLTest.ar(input,
            x: LFSaw.ar(\readFreq.kr(23)).range(0, 1), y: 0.48, // where the texture is read
            width: 2048, height: 512, nVectors: 5,              // 2**5 blocks of 64 samples = 2048 = width
            uniformArray: \uniforms.kr([0.999, 1, 1, 0, 0, 0.27, 0.02]),
            viewAspect: 4/3);
        LeakDC.ar(out[0] * 0.3).tanh.dup
    }.play;
    )

    a.set(\uniforms, [0.99, 1, 1, 0, 0.1, 0.3, 0.05]);
    a.free;

`opengl.scd` has a longer one.

| argument | |
|---|---|
| `input` | audio sent to the shader |
| `gain` | output gain |
| `x`, `y` | read position in the texture, 0 to 1, audio rate |
| `width`, `height` | size of the texture |
| `nVectors` | the shader sees the last `2 ** nVectors` blocks of audio |
| `uniformArray` | control values, `aux1`, `aux2`, ... in both shaders |
| `path` | shader folder, default `Platform.userExtensionDir/OpenGLTest` |
| `frameRate` | shader steps per second. Default: one per audio block, so a simulation sounds the same on any GPU that keeps up. 0: as fast as the GPU goes |
| `viewAspect` | shape of the image in the window, default the texture's |
| `fullscreen` | 1 starts in fullscreen |
| `window` | `Rect` on the desktop, e.g. on a projector |

On Linux, F, F11 or a double click in the window toggles fullscreen, Esc leaves it.

### Shaders

A shader folder has four files with fixed names: `shader.vert` and `shader.frag` render the texture, `post.vert`
and `post.frag` draw it in the window. They are compiled when the synth starts.

- the default set: `shader.frag` is the wave equation (`aux1` damping, `aux2` delta, `aux3` space), `post.frag` is a
  camera over water with the texture as its height (`aux4` time, `aux5` and `aux6` camera angles, `aux7` scale; at 0
  the water is flat)
- `raymarch/`: a raymarched fractal, 11 uniforms (`aux1` and `aux2` camera angles, `aux4` time)

What they can declare, besides `aux1` ... `auxN`:

| `shader.frag` | |
|---|---|
| `data[]` | the audio, `ssboSize` samples (buffer at binding 2) |
| `lastWriteIdx` | where the newest block goes in `data` |
| `previousFrame`, `previousFrame2` | the last two frames |
| `resolution` | size of the texture |
| `time`, `deltaTime` | seconds |

| `post.frag` | |
|---|---|
| `frame` | the texture |
| `resolution`, `texResolution` | size of the window, size of the texture |
| `viewAspect`, `time` | |

### Environment variables (Linux)

- `SCGRAPHICS_GPU=integrated`: on laptops with two GPUs, do not use the NVIDIA one
- `SCGRAPHICS_STATS=1`: print frames per second and dropped frames

### Requirements

- OpenGL 4.3 (macOS stops at 4.1, so it does not run there)
- CMake >= 3.5
- SuperCollider source code
- Linux: libepoxy, X11 (or XWayland)
- Windows: glad (generated for OpenGL 4.4 core, or 4.3), GLFW

### Building

Clone the project:

    git clone https://github.com/aleksandarkoruga/opengltest
    cd opengltest
    mkdir build
    cd build

On Windows get glad and GLFW, and replace the placeholders in CMakeLists.txt
(or pass `-DGLAD_DIR=... -DGLFW_DIR=...`):

    PATH_TO_GLAD    folder with include/ and src/glad.c
    PATH_TO_GLFW    folder with include/ and lib-vc2019/

Then, use CMake to configure and build it:

    cmake .. -DCMAKE_BUILD_TYPE=Release
    cmake --build . --config Release
    cmake --build . --config Release --target install

You may want to manually specify the install location in the first step to point it at your
SuperCollider extensions directory: add the option `-DCMAKE_INSTALL_PREFIX=/path/to/extensions`. The plugin, the class and the
shaders go to `OpenGLTest` in there.

It's expected that the SuperCollider repo is cloned at `../supercollider` relative to this repo. If
it's not: add the option `-DSC_PATH=/path/to/sc/source`.

### Developing

Use the command in `regenerate` to update CMakeLists.txt when you add or remove files from the
project. You don't need to run it if you only change the contents of existing files. You may need to
edit the command if you add, remove, or rename plugins, to match the new plugin paths. Run the
script with `--help` to see all available options.
