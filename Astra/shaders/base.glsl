layout(push_constant) uniform View{
 vec3 eye;float time;
 vec3 right;float tx;
 vec3 up;float ty;
 vec3 dir;float mode;
 vec3 focus;float quality;
 vec3 flash;float intensity;
 vec3 wheel;float exposure;
 vec3 light;float radius;
} c;
const vec3 sun=vec3(-.895591,.239972,.374607);
const vec3 sunColor=vec3(4.12,3.045,2.07);
const vec3 haze=vec3(.536,.721,.925);
const float nearZ=.075;
float sq(float a){return a*a;}
float sat(float v){return clamp(v,0.,1.);}
vec3 aim(vec2 uv){vec2 s=uv*2.-1.;return c.dir+s.x*c.right*c.tx-s.y*c.up*c.ty;}
vec3 lightSpace(vec3 p,float r,float texels){
 vec3 a=normalize(cross(sun,vec3(0,0,1))),b=cross(sun,a);
 mat3 basis=transpose(mat3(a,b,sun));
 vec3 origin=basis*c.focus;
 float spacing=r*2./texels;
 origin.xy=round(origin.xy/spacing)*spacing;
 vec3 d=basis*p-origin;
 return vec3(d.xy/r,.5+d.z/(r*5.));
}
vec3 sky(vec3 d){
 float u=clamp(d.z,0.,1.);
 float a=clamp(dot(d,sun),0.,1.);
 vec3 col=mix(haze,vec3(.025,.163,.457)*(1.-c.eye.z*.000065),pow(u,.335)*smoothstep(0.,.045,u));
 col+=vec3(.218,.125,.043)*pow(1.-u,5.)*(.44-.49*d.x);
 col+=vec3(1.,.72,.38)*(.43*pow(a,9.)+1.6*pow(a,170.)+6.*pow(a,1200.)+24.*smoothstep(.999973,.999986,a));
 return col;
}
layout(binding=0) uniform sampler3D tex;
layout(binding=1) uniform sampler2D maps;
float noise3(vec3 p){return textureLod(tex,p/128.,0).r;}
vec2 coast(vec2 p){return (p-vec2(0,3500))/16384.+.5;}
float weather(vec2 p){
 vec2 uv=(p+vec2(0,3*c.time))/32768.+.5;
 float limit=max(abs(uv.x-.5),abs(uv.y-.5));
 return textureLod(maps,uv,0).g*(1.-smoothstep(.484,.5,limit));
}
float cloudShadow(vec3 p){
 float w=weather(p.xy+sun.xy*max(0.,1050.-p.z)/sun.z);
 return 1.-.49*smoothstep(.15,.83,w)*(1.-smoothstep(800.,1700.,p.z));
}
