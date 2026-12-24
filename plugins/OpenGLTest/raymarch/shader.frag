#version 430 core

#define M_PI 3.1415926535897932384626433832795


// //////////////////////////////////////////////////////////////////////
// DO NOT CHANGE



layout(location = 0) uniform int ssboSize; // Size of the SSBO (number of elements)
layout(location = 3) uniform vec2 resolution;
layout(location = 4) uniform sampler2D previousFrame;
layout(location = 5) uniform sampler2D previousFrame2;

layout(location = 6) uniform int     lastWriteIdx; //last write index from audio thread to ssbo DataBuffer
layout(std430, binding = 2) buffer DataBuffer {
    float data[];
};


// ADD AS MANY UNIFORMS AS YOU WANT TO PUSH FROM SC -> NAME THEM aux1,aux2,..,auxN for N sized input vector in SC
layout(location = 7) uniform float     aux1;
layout(location = 8) uniform float     aux2;
layout(location = 9) uniform float     aux3;
layout(location = 10) uniform float    aux4;
layout(location = 11) uniform float    aux5;
layout(location = 12) uniform float    aux6;
layout(location = 13) uniform float    aux7;
layout(location = 14) uniform float    aux8;
layout(location = 15) uniform float    aux9;
layout(location = 16) uniform float    aux10;
layout(location = 17) uniform float    aux11;



layout(location = 0) out vec4 fragColor;  // Output to the framebuffer

// //////////////////////////////////////////////////////////////////////


// Antialiasing level. Make it 2 or 3 if you have a fast machine
#define AA 2
//setup 
const vec3 lookAt= vec3(0,0,0);
const vec3 camPos= vec3(0.25,0.15,0.35);
const vec3 upVec= vec3(0,1,0);


const float halfTanFov = 0.75;
const float extColor = 0.19038;

//extInScale2,extAmp1	

const vec4 juliaQ = vec4(0.008,0.008,0.007,0.4);
const float extOutScale1=1;
const float extOutScale2= 0.25;
const float extInScale1 = 0.15;
const float amtM1 =10.049;
const float amtM2 =20.4129;
const float amtM3= 30.2109;



const float scalePrev = 0.0;
const float mixPrev = 0.0;

float inTime ;

const float extAmp2 =1;
const float extScale =1.039;
const float extScaleM =0.5;
const float sFrequency =1.002;
const float pFrequency=0.0223;
const float mixM = 0;



vec4 orb; 
//vec4 vid;

vec2 getPositionFromAngle(float radians, float distance) {
    // Wrap the angle around 2*M_PI
    float wrappedAngle = mod(radians, 2.0 * M_PI);
    
    // Calculate the x and y position using polar coordinates
    float x = distance * cos(wrappedAngle);
    float y = distance * sin(wrappedAngle);
    
    return vec2(x, y);
}

mat4 lookAtMatrix(vec3 cameraPosition, vec3 lookAtPosition, vec3 upVector) {
    // Calculate the forward direction (z-axis)
    vec3 zAxis = normalize(cameraPosition - lookAtPosition);
    
    // Calculate the right direction (x-axis)
    vec3 xAxis = normalize(cross(upVector, zAxis));
    
    // Calculate the up direction (y-axis)
    vec3 yAxis = cross(zAxis, xAxis);
    
    // Construct the view matrix
    mat4 viewMatrix = mat4(
        vec4(xAxis.x, yAxis.x, zAxis.x, 0.0),
        vec4(xAxis.y, yAxis.y, zAxis.y, 0.0),
        vec4(xAxis.z, yAxis.z, zAxis.z, 0.0),
        vec4(-dot(xAxis, cameraPosition), -dot(yAxis, cameraPosition), -dot(zAxis, cameraPosition), 1.0)
    );
    
    return viewMatrix;
}


	vec3 DE(vec3 z0)
	{
    float r	 = length(z0);
	float scale = 3.1;
	float CX = 1.0;
    float CY = 1.0;
    float CZ = 1.0;
    float t = 0.0;
    int i = 0;
    for (i=0;i<1 && r<10.0;i++){
 
     // Rotation around z-axis
       float angle = -0.1;
       float x2 = cos(angle)*z0.x + sin(angle)*z0.y;
       float y2 = -sin(angle)*z0.x + cos(angle)*z0.y;
       z0.x = x2; z0.y = y2;
 
 
      z0.x=abs( z0.x); z0.y=abs( z0.y); z0.z=abs( z0.z);
      if( z0.x- z0.y<0.0){t= z0.y; z0.y= z0.x; z0.x=t;}
      if( z0.x- z0.z<0.0){t= z0.z; z0.z= z0.x; z0.x=t;}
      if( z0.y- z0.z<0.0){t= z0.z; z0.z= z0.y; z0.y=t;}
 
        // Reverse rotation around z-axis
       angle = -angle;
       x2 = cos(angle)*z0.x + sin(angle)*z0.y;
       y2 = -sin(angle)*z0.x + cos(angle)*z0.y;
       z0.x = x2; z0.y = y2;
 
       z0.x=scale* z0.x-CX*(scale-1.0);
       z0.y=scale* z0.y-CY*(scale-1.0);
       z0.z=scale* z0.z;
      if( z0.z>0.5*CZ*(scale-1.0))  z0.z-=CZ*(scale-1.0);
 
 
      // Extra folding step
      if(z0.x+z0.y<1.0){t=-z0.y;z0.y=-z0.x;z0.x=t;}
      if(z0.x+z0.z<0.0){t=-z0.z;z0.z=-z0.x;z0.x=t;}
      if(z0.y+z0.z<0.0){t=-z0.z;z0.z=-z0.y;z0.y=t;}
 
 
      //r=length(z0);
   }
   return z0;//(sqrt(r)-2.0)*pow(scale,float(-i));//the estimated distance
  }
 

float sphereSDF(vec3 p) {
    return length(p) - 1.0;
}
vec3 cartopol(vec3 x)
{
	float r=sqrt(x.x*x.x+x.y*x.y+x.z*x.z);
    float theta=acos(x.z/r);
    float phi=atan(x.y,x.x);
    return vec3(r,theta,phi);
}
vec3 poltocar(vec3 _in)
{
	float x=_in.x*sin(_in.y)*cos(_in.z);
    float y=_in.x*sin(_in.y)*sin(_in.z);
    float z=_in.x*cos(_in.y);
    return vec3(x,y,z);
}

vec4 normalizeQ(vec4 q)
{
float norm = sqrt(q.x*q.x + q.y*q.y + q.z*q.z + q.w*q.w);
return q/norm;
}
vec4 pToQ(vec3 p)
{
	return normalizeQ(vec4(p,0.0));
}

vec4 mulQ(vec4 q1,vec4 q2)
{
vec4 q;
q.x = (q1.w * q2.x) + (q1.x * q2.w) + (q1.y * q2.z) - (q1.z * q2.y);
q.y = (q1.w * q2.y) - (q1.x * q2.z) + (q1.y * q2.w) + (q1.z * q2.x);
q.z = (q1.w * q2.z) + (q1.x * q2.y) - (q1.y * q2.x) + (q1.z * q2.w);
q.w = (q1.w * q2.w) - (q1.x * q2.x) - (q1.y * q2.y) - (q1.z * q2.z);
return q;

}
vec2 cMult(vec2 in1,vec2 in2){
float c=in2.x;
float d=in2.y;
float a=in1.x;
float b=in1.y;

return vec2( a*c-b*d, (a+b)*(c+d)-a*c-b*d);
}
vec3 stMap(vec3 p,vec4 params)
{
float k1=params.x;
float k2=params.y;
float s1=params.z;
float s2=params.w;

return vec3(
mod(p.x+p.z,1.0),
mod(p.y+p.z+k1*sin(s1/(2.0*M_PI)),1.0),
mod(p.z+k1*sin(s1/(2*M_PI))+k2*sin(s2/(2.0*M_PI)),1.0)
);


}


/*
vec3 mandelbulb(vec3 p)
{
vec3 p2=pow(p,vec3(2));
float xy2=1/(max(p2.x+p2.y,1e-6));
return vec3(	((3*p2.z-p2.x-p2.y)*p.x*(p2.x-3*p2.y))*xy2,
	((3*p2.z-p2.x-p2.y)*p.y*(3*p2.x-p2.y))*xy2,
	p.z*(p2.z-3*p2.x-3*p2.y));

}*/

float hash( vec3 p ) {
	float h = dot(p,vec3(127.1,311.7,895.1));	
    return fract(sin(h)*43758.5453123);
}
float noise( in vec3 p ) {
    vec3 i = floor( p );
    vec3 f = fract( p );	
	vec3 u = f*f*(3.0-2.0*f);
    return -1.0+2.0*mix(mix(   mix( hash( i + vec3(0.0,0.0,0.0) ), hash( i + vec3(1.0,0.0,0.0) ), u.x)     ,  mix( hash( i + vec3(0.0,1.0,0.0) ),       hash( i + vec3(1.0,1.0,0.0) ), u.x), u.y),
	  mix( hash( i + vec3(0.0,0.0,1.0) ), hash( i + vec3(1.0,0.0,1.0) ), u.x)  ,u.z
	
	);
}
float octave(vec3 uv, float choppy) {
    uv += noise(uv);        
    vec3 wv = 1.0-abs(sin(uv));
    vec3 swv = abs(cos(uv));    
    wv = mix(wv,swv,wv);
    return pow(1.0-pow(wv.x * wv.y,0.65),choppy);
}





/*
float mapM( vec3 p, float s )
{
vec3 initpos=p;

float scale = extInScale1;	
	orb = vec4(1000.0); 
	for( int i=0; i<8;i++ )
	{
	
		
	
	

	//p= 2*(-0.5+fract(mandelbulb(fract(p*extInScale2))));
	//p=1/(1+mandelbulb(p));

	float r2 = abs(fract((dot(initpos,p))));
	r2=max(exp(-1.0*(r2)),r2);
    orb = min( orb, vec4(abs(p),r2) );	
	float k = s/(pow(r2,extOutScale2));  
	p*= k;
	scale*= k;
	}
	return (extOutScale1*length(p)); 


}
*/

float mapMS(vec3 q){
    
    // Layer one. The ".05" on the end varies the hole size.
 	vec3 p = abs(fract(q/3.)*3. - 1.5);
 	float d = min(max(p.x, p.y), min(max(p.y, p.z), max(p.x, p.z))) - 1. + .05;
    
    // Layer two.
    p =  abs(fract(q) - .5);
 	d = max(d, min(max(p.x, p.y), min(max(p.y, p.z), max(p.x, p.z))) - 1./3. + .05);
   
    // Layer three. 3D space is divided by two, instead of three, to give some variance.
    p =  abs(fract(q*2.)*.5 - .25);
 	d = max(d, min(max(p.x, p.y), min(max(p.y, p.z), max(p.x, p.z))) - .5/3. - .015); 

    // Layer four. The little holes, for fine detailing.
    p =  abs(fract(q*3./.5)*.5/3. - .5/6.);
 	return max(d, min(max(p.x, p.y), min(max(p.y, p.z), max(p.x, p.z))) - 1./18. - .015);
    //return max(d, max(max(p.x, p.y), p.z) - 1./18. - .024);
    //return max(d, length(p) - 1./18. - .048);
    
    //p =  abs(fract(q*3.)/3. - .5/3.);
 	//return max(d, min(max(p.x, p.y), min(max(p.y, p.z), max(p.x, p.z))) - 1./9. - .04);
}





float mapWorking( vec3 p, float s )
{
	float scale = extInScale1;	
	orb = vec4(10.0); 
	vec2 coord=(gl_FragCoord.xy/float(resolution))-0.5;
	vec2 del=vec2(1.0);
	p=p+data[int(abs(p.x * aux3))%ssboSize ];
	//vec4 prevL=4*texture(previousFrame,+coord)-texture(previousFrame, del*vec2(0,-1)+coord)-texture(previousFrame,del*vec2(-1,0)+ coord)-texture(previousFrame, del*vec2(0,1)+coord)-texture(previousFrame,del*vec2(1,0)+coord);
	

	
	for( int i=0; i<8;i++ )
	{
	
		p = -1.0 + 2.0*fract(0.5*p+0.5);
	vec3 q=p;


	
	p= stMap(p,juliaQ)-q;

	
	
	p=(q-p*mixM);

	
	//p= mix(p,prevL.xyz*scalePrev,mixPrev	);
	
	

		float r2 = dot(p,p);
		
        orb = min( orb, vec4(abs(p),r2) );
		float k = s/(pow(r2,aux8*extOutScale2));

		p     *= k;
		scale *= k+(aux8*sFrequency);
	}
	
	
		p=extAmp2*aux5*p- vec3(pFrequency* coord,aux8*sFrequency);

	float r2 = dot(p,p);
		
        orb = min( orb, vec4(abs(p),r2) );
	


	
	return (extOutScale1*aux7/scale);	
} 

float de001( vec3 p0){
    vec4 p = vec4(p0, 1.);
    p.xyz=abs(p.xyz);
    if(p.x < p.z)p.xz = p.zx;
    if(p.z < p.y)p.zy = p.yz;
    if(p.y < p.x)p.yx = p.xy;
    for(int i = 0; i < 8; i++){
      p.xyz = abs(p.xyz);
      uint seed = uint(p.x+p.y+p.z);
      p*=(2./clamp(dot(p.xyz,p.xyz),0.,1.));
      p.xyz-=vec3(.6,.9,2.2);
    }
    float m = 1.0;
    p.xyz-=clamp(p.xyz,-m,m);
	return length(p);
  }
   float de002(vec3 p0){
    p0 = mod(p0, 2.)-1.;
    vec4 p = vec4(p0, 1.);
    p=abs(p);
    if(p.x < p.z)p.xz = p.zx;
    if(p.z < p.y)p.zy = p.yz;
    if(p.y < p.x)p.yx = p.xy;
    for(int i = 0; i < 8; i++){
      if(p.x < p.z)p.xz = p.zx;
      if(p.z < p.y)p.zy = p.yz;
      if(p.y < p.x)p.yx = p.xy;
      p.xyz = abs(p.xyz);
      p*=(1.6/clamp(dot(p.xyz,p.xyz),0.6,1.));
      p.xyz-=vec3(0.7,1.8,0.5);
      p*=1.2;
    }
    float m = 1.5;
    p.xyz-=clamp(p.xyz,-m,m);
    return length(p.xyz)/p.w;
  }
float map(vec3 p, float s)
{
//float b =0.4;
  //return mapWorking(p,s);//+ length(abs(p) - b)/s;

  float res=mapWorking(p,s);
  float radius=1-fract(res)+ 1.0- fract( aux9*abs(s*res)+aux10*mapMS(p*s)+aux11* de002(p));
  //for(int i=0;i<4;i++)
  //{
  //radius+=mapMS(radius* p);
  //}
  
  return ((length(p) - radius))/s; // min(res/s,((length(p) - radius))/s);

}

float trace( in vec3 ro, in vec3 rd, float s )
{
	float maxd = 10;
    float t =5e-1;
    for( int i=0; i<32; i++ )
    {
	    float precis = 1e-3*t ;
        
	    float h = map( ro+rd*t, s );
		//if(i==0)
		//h=0.001;
		if(h<precis && t<5e-4)
		{
			h+=1e-3;
		}

        if( h<precis||t>maxd ) break;
        t += h;
    }

     if( t>maxd ) t=-1.0;
    return t;//min(t,0.1/(t+0.00000000001));
}

vec3 calcNormal( in vec3 pos, in float t, in float s )
{
    float precis = 1e-4 * t;

    vec2 e = vec2(1.0,-1.0)*precis;
    return normalize( e.xyy*map( pos + e.xyy, s ) + 
					  e.yyx*map( pos + e.yyx, s ) + 
					  e.yxy*map( pos + e.yxy, s ) + 
                      e.xxx*map( pos + e.xxx, s ) );
}
vec3 phongContribForLight(vec3 k_d, vec3 k_s, float alpha, vec3 p, vec3 eye,
                          vec3 lightPos, vec3 lightIntensity) {
    vec3 N =  k_d;
    vec3 L = normalize(lightPos - p);
    vec3 V = normalize(eye - p);
    vec3 R = normalize(reflect(-L, N));
    
    float dotLN = dot(L, N);
    float dotRV = dot(R, V);
    
    if (dotLN < 0.0) {
        // Light not visible from this point on the surface
        return vec3(0.0, 0.0, 0.0);
    } 
    
    if (dotRV < 0.0) {
        // Light reflection in opposite direction as viewer, apply only diffuse
        // component
        return lightIntensity * (k_d * dotLN);
    }
    return lightIntensity * (k_d * dotLN + k_s * pow(dotRV, alpha));
}
vec3 phongIllumination(vec3 k_a, vec3 k_d, vec3 k_s, float alpha, vec3 p, vec3 eye) {
    const vec3 ambientLight = 0.5 * vec3(1.0, 1.0, 1.0);
    vec3 color = ambientLight * k_a;
    
    vec3 light1Pos = vec3(4.0 * sin(inTime),
                          2.0,
                          4.0 * cos(inTime));
    vec3 light1Intensity = vec3(0.1, 0.1, 0.1);
    
    color += phongContribForLight(k_d, k_s, alpha, p, eye,
                                  light1Pos,
                                  light1Intensity);
    
    vec3 light2Pos = vec3(2.0 * sin(0.0037 * inTime),
                          2.0 * cos(0.00037 * inTime),
                          2.0);
    vec3 light2Intensity = vec3(0.04, 0.04, 0.04);
    
    color += phongContribForLight(k_d, k_s, alpha, p, eye,
                                  light2Pos,
                                  light2Intensity);    
    return color;
}

vec4 render( in vec3 ro, in vec3 rd, in float anim )
{
    // trace	
    vec3 col = vec3(0.0);
			float t =0;

	vec3 measuredDist=vec3(0);

    for(int i=0; i<1;++i){

t= trace( ro + measuredDist, rd, anim );

	if( t>1e-4 )
    {
        vec4 tra = orb;
        vec3 pos = ro + t*rd;
        vec3 nor = calcNormal( pos, t, anim );
			// vid= 1.0*texture(previousFrame2,1080.0*( fract((2*1.0800*pos))).xy );

        // lighting
        vec3  light1 = vec3(  0.577, 0.577, -0.577 );
        vec3  light2 = vec3( 0.707, 0.000,  0.707 );
        float key = clamp( dot( light1, nor ), 0.0, 1.0 );
        float bac = clamp( 0.2 + 0.8*dot( light2, nor ), 0.0, 1.0 );
        float amb = (0.5+0.5*nor.y);
        float ao = pow( clamp(tra.w*2.0,0.0,1.0), 1.2 );

        vec3 brdf  = 1.0*vec3(0.10,0.40,0.40)*amb*ao;
        brdf += 1.0*vec3(1.00,1.00,0.30)*key*ao;
        brdf += 1.0*vec3(0.20,0.40,0.60)*bac*ao;

        // material		
        vec3 rgb = vec3(1.0);
        rgb = mix( rgb, vec3(0.1,0.10,0.1), clamp(tra.y,0.0,1.0) );
        rgb = mix( rgb, vec3(0.02,0.02,0.02), pow(clamp(1.0-2.0*tra.z,0.0,1.0),2.0) );

        // color
        col =  (  
		abs( (phongIllumination(nor, cross(nor,pos), vec3(1.0), clamp(t/length(orb),0.0,1.0), pos, ro) )*
		rgb*brdf)+exp(-extColor*t)   
		);
									
		measuredDist = normalize(rd)*t;
    }
	}
    return vec4(sqrt(col),clamp(t/length(orb),0.0,1.0));
//return vec4(col,1);

}


vec4 renderOld( in vec3 ro, in vec3 rd, in float extScale )
{
    // trace	
    vec3 col = vec3(0.0);
    float t = trace( ro, rd, extScale );
    if( t>0 )
    {
        vec4 tra = orb;
        vec3 pos = ro + t*rd;
        vec3 nor = calcNormal( pos, t, extScale );

	//	col=phongIllumination(nor, nor, vec3(1.0), 1.0, pos, ro);


        // lighting
        vec3  light1 = vec3(  0.577, 0.577, -0.577 );
        vec3  light2 = vec3( -0.107, 0.000,  0.707 );
        float key = clamp( dot( light1, nor ), 0.0, 1.0 );
        float bac = clamp( 0.2 + 0.8*dot( light2, nor ), 0.0, 1.0 );
        float amb = (0.5+0.5*nor.y);
        float ao = pow( clamp(tra.y*2.0,0.0,1.0), 1.2 );

        vec3 brdf  = 1.0*vec3(0.3,0.3,0.3)*amb*ao;
        brdf += 1.0*vec3(0.40,0.40,0.40)*key*ao;
        brdf += 1.0*vec3(0.10,0.10,0.10)*bac*ao;

        // material		
        vec3 rgb = vec3(1.0);
        rgb = mix( rgb, vec3(0.2,0.2,0.2), clamp(3.0*tra.y,0.0,1.0) );
        rgb = mix( rgb, vec3(0.35,0.35,0.35), pow(clamp(1.0-2.0*tra.y,0.0,1.0),5.0) );

        // color
        col = rgb*brdf.xyz*exp(-1.1*t*(1+length(ro)));
		
       //col=(mix((abs(col)),abs((_col*vec3(1.1,1.0,0.999))),0.5));
    }
	
    return vec4(pow(abs(col),vec3(extColor)),1); //vec4(col.xyz,1-(t*0.01)); //*(1-(1/(1+abs(t))));
//	return vec4(vec3(t*extColor),1.0);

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
void main()
{   
    inTime = aux4;
    vec2 posxy = getPositionFromAngle(aux1,aux2);
    mat4 camM = lookAtMatrix(  camPos+vec3(posxy,0) , lookAt, upVec);
    vec2 onePix = 1.0 / resolution;
    vec2 coord = gl_FragCoord.xy * onePix;

	
    // ////////////////////////
    
	//prev=texture(previousFrame,gl_FragCoord.xy);

    vec4 ren;
    vec3 tot = vec3(0.0);
    #if AA>1
    for( int jj=0; jj<AA; jj++ )
    for( int ii=0; ii<AA; ii++ )
    #else
    int ii = 1, jj = 1;
    #endif
    {
        vec2 q = gl_FragCoord.xy +vec2(float(ii),float(jj))/float(AA);
        vec2 pp = ((q-(0.5*resolution.xy)));
	//	pp*=texdim0.x/ texdim0.y;
		
        
		vec3 p=vec3(camM[3]);
		vec3 w=mat3(camM)*normalize(vec3(pp*vec2(1,-1),resolution.x/(-2*halfTanFov*extScaleM )));
		


//extScale
		ren=render( p, w, aux6 );
        tot +=ren.xyz ;
    }
    
    tot = tot/float(AA*AA);
	float distOut =1-mod( length(tot.xyz),1.0); 
    fragColor = vec4( distOut,distOut,distOut,1);

    // ////////////////////////


	
}



