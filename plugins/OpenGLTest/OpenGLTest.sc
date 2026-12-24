// OpenGL render engine: renders shader.frag (with post.frag for the window) on its own
// thread, feeds `input` into the shader as an SSBO and reads the rendered RGBA texture
// back at (x, y) in [0, 1] as four audio outputs.
//
// width, height: size of the rendered texture
// nVectors:      log2 of the number of audio blocks kept in the SSBO (2 ** nVectors * blockSize samples)
// uniformArray:  control values, available in both shaders as aux1, aux2, ... auxN
// path:          folder with shader.vert, shader.frag, post.vert, post.frag
// frameRate:     frames (shader steps) per second of audio time. Default: one per audio
//                block (SampleRate / BlockSize, 750 at 48 kHz / 64), so a simulation in
//                shader.frag runs the same whatever the GPU's speed. Higher = more steps
//                per block (if the GPU keeps up), lower = fewer. 0 = free-running, as fast
//                as the GPU renders (the shader's time then follows the GPU, not the sound).
//                Can be modulated (control rate). Shaders may declare `uniform float time`
//                and `uniform float deltaTime` (seconds of audio time; wall clock when free).
// viewAspect:    width / height of the window and of the image post.frag draws in it.
//                0 (default) = the texture's, right for shaders that show the texture.
//                Scenes that only sample it (a camera over a height map) can set their own
//                (16/9 ...). post.frag may declare `uniform float viewAspect` and
//                `uniform vec2 texResolution`. Set when the synth starts.
// fullscreen:    1 = open fullscreen (on the monitor the window opens on).
// window:        Rect(x, y, width, height) on the desktop, e.g. on the projector; nil = default.
//                In the window (Linux): F, F11 or a double click toggles fullscreen, Esc leaves it.
OpenGLTest : MultiOutUGen {
	*ar { |input, gain = 1.0, x = 0.5, y = 0.5, width = 512, height = 512, nVectors = 5, uniformArray, path, frameRate, viewAspect = 0, fullscreen = 0, window|
		var uniforms = uniformArray.dereference.asArray.flat;
		var signals, file_args;

		path = (path ?? { Platform.userExtensionDir +/+ "OpenGLTest" }).asString;
		// patches written on Windows use "\\OpenGLTest\\": backslashes are not separators here
		if(thisProcess.platform.name != \windows) { path = path.replace("\\", "/") };
		path = path.standardizePath.withTrailingSlash;
		file_args = [path.size] ++ path.ascii;

		// the C++ reads input, gain, x and y sample by sample
		signals = [input, gain, x, y].collect { |sig| if(sig.rate == \audio) { sig } { K2A.ar(sig) } };

		frameRate = frameRate ?? { SampleRate.ir / BlockSize.ir };

		// these go last, after the path: the plugin reads them only if they are there
		window = if(window.notNil) { [window.left, window.top, window.width, window.height] } { -1 ! 4 };
		^this.multiNew('audio', *(signals ++ [width, height, nVectors, frameRate, uniforms.size] ++ uniforms ++ file_args
			++ [viewAspect, fullscreen] ++ window));
	}

	init { | ... theInputs |
		inputs = theInputs;
		^this.initOutputs(4, rate)
	}

	checkInputs { ^this.checkValidInputs }
}
