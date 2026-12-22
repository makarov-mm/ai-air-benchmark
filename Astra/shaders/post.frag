#version 460
#include "base.glsl"
layout(location=0) in vec2 uv;
layout(location=0) out vec4 result;
layout(binding=9) uniform sampler2D adaptation;
layout(binding=5) uniform sampler2D scene;
layout(binding=6) uniform sampler2D depthTex;
layout(binding=8) uniform sampler2D overlay;
layout(binding=7) uniform sampler2D clouds;
vec3 tone(vec3 x){
 x=max(vec3(0.),x*c.exposure*texelFetch(adaptation,ivec2(0),0).r);
 vec3 f=(x*(2.15*x+.106))/(x*(2.06*x+.78)+.163);
 f=clamp(f*.995,0.,1.);
 return pow(f,vec3(.45455));
}
float lum(vec3 a){return dot(a,vec3(.27,.64,.09));}
void main(){
 vec2 pixel=1./textureSize(scene,0);
 vec3 mid=texture(scene,uv).rgb;
 vec3 n=texture(scene,uv-vec2(0,pixel.y)).rgb,s=texture(scene,uv+vec2(0,pixel.y)).rgb;
 vec3 w=texture(scene,uv-vec2(pixel.x,0)).rgb,e=texture(scene,uv+vec2(pixel.x,0)).rgb;
 float l=lum(mid),l0=lum(n),l1=lum(s),l2=lum(w),l3=lum(e);
 float range=max(max(max(l,l0),l1),max(l2,l3))-min(min(min(l,l0),l1),min(l2,l3));
 if(range>max(.036,l*.165)){
 vec2 axis=vec2(l0-l1,l3-l2);
 axis=axis/(length(axis)+.001)*pixel*.75;
 mid=mix(mid,(texture(scene,uv+axis).rgb+texture(scene,uv-axis).rgb)*.5,.57);
 mid=mix(mid,(n+s+w+e)*.25,.148);
 }
 float depth=nearZ/max(.000001,texture(depthTex,uv).x);
 vec2 cpixel=1./textureSize(clouds,0);
 vec2 q=uv/cpixel-.5;
 vec4 cloud=vec4(0);float mass=0.;
 for(int i=-1;i<=1;i++)for(int j=-1;j<=1;j++){
 vec2 k=round(q)+vec2(i,j);
 vec2 p=(k+.5)*cpixel;
 float z=nearZ/max(.000001,texture(depthTex,p).r);
 float w=exp2(-1.6*dot(q-k,q-k))*mix(.008,1.,smoothstep(.72,.93,min(z,depth)/max(z,depth)));
 mass+=w;cloud+=texture(clouds,p)*w;
 }
 cloud/=mass;
 if(depth<55.)cloud=mix(vec4(0,0,0,1),cloud,smoothstep(13.,55.,depth));
 else if(depth<abs(c.eye.z-700.)*.32&&c.eye.z<635.)cloud=vec4(0,0,0,1);
 vec3 bloom=vec3(0);
 for(int i=0;i<10;i++){
 float a=i*2.39996;vec2 p=uv+vec2(cos(a),sin(a))*pixel*(2.+float(i)*1.44);
 bloom+=clamp(texture(scene,p).rgb+texture(overlay,p).rgb-1.42,0.,8.);
 }
 vec3 col=(mid+bloom*.009)*cloud.a+cloud.rgb;
 vec4 effects=texture(overlay,uv);
 col=col*(1.-effects.a)+effects.rgb;
 col=mix(vec3(lum(col)),col,1.14);
 vec3 d=normalize(aim(uv));
 float sd=dot(c.dir,sun);
 if(sd>0.){
 vec2 sp=.5+.5*vec2(dot(c.right,sun)/c.tx,-dot(c.up,sun)/c.ty)/sd;
 float vis=(1.-smoothstep(.42,.52,max(abs(sp.x-.5),abs(sp.y-.5))))*texture(clouds,sp).a;
 if(vis>.01){
 float visible=0.;
 for(int i=-1;i<=1;i++)for(int j=-1;j<=1;j++){
 visible+=texture(depthTex,sp+vec2(i,j)*pixel*3.5).r==0.?1./9.:0.;
 }
 vis*=visible;
 col+=vec3(.24,.119,.047)*vis*pow(sat(dot(d,sun)),11.);
 vec2 r=uv-(vec2(.5)-.55*(sp-.5));r.x*=c.tx/c.ty;
 col+=vec3(.02,.057,.065)*vis*(1.-smoothstep(.036,.054,length(r)));
 }
 }
 result=vec4(clamp(tone(col*(1.-.215*dot(uv-.5,uv-.5)))*1.055-.028,0.,1.),1.);
}
