#pragma once
#include "math3.h"
struct Mat{
 V color;
 float rough,metal,alpha,effect;
 Mat(unsigned rgb=0xffffff,float r=.7f,float m=0,float a=1,float e=0):rough(r),metal(m),alpha(a),effect(e){
 auto lin=[](unsigned x){float c=(x&255)/255.f;return c*(c*(c*.305306f+.682171f)+.012523f);};
 color={lin(rgb>>16),lin(rgb>>8),lin(rgb)};
 }
};
struct Vertex{ V p,n; Mat m; };
struct Mesh{
 std::vector<Vertex> v,trans;
 void clear(){v.clear();trans.clear();}
 void vert(V p,V n,Mat m){(m.alpha<.999f?trans:v).push_back({p,n,m});}
 void tri(V a,V b,V c,Mat m){V n=unit(cross(b-a,c-a),Z);vert(a,n,m);vert(b,n,m);vert(c,n,m);}
 void quad(V a,V b,V c,V d,Mat m){tri(a,b,c,m);tri(a,c,d,m);}
 void box(V p,V size,Mat m){
 V u=X*size.x*.5f,w=Y*size.y*.5f,h=Z*size.z*.5f;
 auto face=[&](V a,V b,V c){quad(p+a-b-c,p+a+b-c,p+a+b+c,p+a-b+c,m);quad(p-a-b-c,p-a-b+c,p-a+b+c,p-a+b-c,m);};
 face(u,w,h);face(w,h,u);face(h,u,w);
 }
 void tube(V a,V b,float radius,Mat m,int sides=8){
 V d=unit(b-a,Z),u=unit(cross(d,fabsf(d.z)<.9f?Z:X))*radius,w=cross(d,u),k=u;
 for(int i=1;i<=sides;i++){
 float r=2*PI*i/sides; V j=u*cosf(r)+w*sinf(r);
 quad(a+k,a+j,b+j,b+k,m);tri(a,a+j,a+k,m);tri(b,b+k,b+j,m);k=j;}
 }
 void ball(V p,V r,Mat m,int sides=12){
 int h=std::max(3,sides/2);
 auto put=[&](int i,int j){float t=2*PI*i/sides,f=PI*(float(j)/h-.5f);V n{cosf(f)*cosf(t),cosf(f)*sinf(t),sinf(f)};vert(p+V{n.x*r.x,n.y*r.y,n.z*r.z},unit({n.x*r.y*r.z,n.y*r.x*r.z,n.z*r.x*r.y}),m);};
 for(int j=0;j<h;j++)for(int i=0;i<sides;i++){
 if(j){put(i,j);put(i+1,j);put(i+1,j+1);}
 if(j<h-1){put(i,j);put(i+1,j+1);put(i,j+1);}
 }
 }
};
