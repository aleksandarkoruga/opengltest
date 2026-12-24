#version 430 core

layout(location = 3) uniform vec2 resolution;

layout(location = 4) uniform sampler2D frame;

uniform vec2 texResolution; // size of the texture shader.frag renders (set by the plugin)
float TexAspect() { return texResolution.y > 0.0 ? texResolution.x / texResolution.y : 1.0; }

layout(location = 0) out vec4 fragColor;  // Output to the framebuffer


float grid(vec2 st, float res)
{
  vec2 grid = fract(st*res);
  return 1.0-(step(res,grid.x) * step(res,grid.y));
}


float saturate (float x)
{
    return min(1.0, max(0.0,x));
}
vec3 saturate (vec3 x)
{
    return min(vec3(1.,1.,1.), max(vec3(0.,0.,0.),x));
}

vec3 bump3y (vec3 x, vec3 yoffset)
{
	vec3 y = vec3(1.,1.,1.) - x * x;
	y = saturate(y-yoffset);
	return y;
}
vec3 spectral_zucconi (float w)
{
    // w: [400, 700]
	// x: [0,   1]
	float x = w;

	const vec3 cs = vec3(3.54541723, 2.86670055, 2.29421995);
	const vec3 xs = vec3(0.69548916, 0.49416934, 0.28269708);
	const vec3 ys = vec3(0.02320775, 0.15936245, 0.53520021);

	return bump3y (	cs * (x - xs), ys);
}

void main() {
    // Calculate aspect ratios
    //float texAspect = 1.0; // 1080x1080 is square   (original line; the shape now comes from the plugin)
    float texAspect = TexAspect(); // the quad on screen has this shape (the plugin letterboxes it)
    float winAspect = resolution.x / resolution.y;
    
    // Compute UV coordinates with letterboxing
    vec2 uv = gl_FragCoord.xy / resolution;
    uv = uv * 2.0 - 1.0; // Convert to [-1,1]

    if (winAspect > texAspect) {
        // Window is wider than texture: add vertical bars
        uv.x *= winAspect / texAspect;
    } else {
        // Window is taller than texture: add horizontal bars
        uv.y *= texAspect / winAspect;
        
    }

    uv = (uv + 1.0) * 0.5; // Convert back to [0,1]

    // Sample texture (clamp to avoid edge artifacts)
    vec4 data = texture(frame, clamp(uv, 0.0, 1.0)); 
    vec3 normal = normalize(vec3(-data.z, 0.2, -data.w));

    //val.x = float(val.x > 0.0)* val.x;
    //val.y = float(val.y < 0.0)* abs(val.y);
    //val.z =0;
    //val*=1.0; 

   
    //float gridLines = clamp(grid((uv+vec2(0.5)+ 0.2 * data.zw) *200.0, 0.15),0.0,1.0)*0.2;
    
    fragColor = vec4(spectral_zucconi( fract(data.x)  ),1.0);   

    //fragColor = vec4(clamp(data.xyz,0.0,1.0),1.0 );
    fragColor += vec4(1) * pow(max(0.0, dot(normal, normalize(vec3(-3, 10, 3)))), 60.0);
}
