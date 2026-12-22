#pragma once
#include <cmath>
#include <algorithm>
#include <cstdint>
#include <array>
#include <vector>
constexpr float PI=3.14159265359f;
constexpr float rad(float d){return d*(PI/180);}
constexpr float deg(float r){return r*(180/PI);}
template<class T,class U,class W> constexpr T clamp(T a,U lo,W hi){return a<T(lo)?T(lo):a>T(hi)?T(hi):a;}
constexpr float sat(float a){return clamp(a,0.f,1.f);}
template<class T> constexpr T mix(T a,T b,float t){return a+(b-a)*t;}
struct V{
 float x=0,y=0,z=0;
 constexpr V operator+(V b)const{return {x+b.x,y+b.y,z+b.z};}
 constexpr V operator-(V b)const{return {x-b.x,y-b.y,z-b.z};}
 constexpr V operator-()const{return {-x,-y,-z};}
 constexpr V operator*(float f)const{return {x*f,y*f,z*f};}
 constexpr V operator/(float f)const{return *this*(1.f/f);}
 V& operator+=(V b){return *this=*this+b;}
 V& operator-=(V b){return *this=*this-b;}
 V& operator*=(float f){return *this=*this*f;}
 V& operator/=(float f){return *this=*this/f;}
};
constexpr V X{1,0,0},Y{0,1,0},Z{0,0,1};
constexpr V operator*(float f,V v){return v*f;}
constexpr float dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
constexpr V cross(V a,V b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
constexpr float len2(V v){return dot(v,v);}
inline float len(V v){return sqrtf(len2(v));}
inline V unit(V v,V fallback={}){float l=len(v);return l>1e-8f?v/l:fallback;}
struct Q{float w=1,x=0,y=0,z=0;};
constexpr Q conj(Q q){return {q.w,-q.x,-q.y,-q.z};}
constexpr Q operator*(Q a,Q b){
 return {a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z,a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w};
}
constexpr V operator*(Q q,V v){V u{q.x,q.y,q.z};return v+2*cross(u,cross(u,v)+q.w*v);}
inline Q norm(Q q){float k=sqrtf(q.w*q.w+q.x*q.x+q.y*q.y+q.z*q.z);return k<1e-10f?Q{}:Q{q.w/k,q.x/k,q.y/k,q.z/k};}
inline Q axis(V v,float r){v=unit(v)*sinf(r*.5f);return {cosf(r*.5f),v.x,v.y,v.z};}
inline Q mix(Q a,Q b,float t){float s=(a.w*b.w+a.x*b.x+a.y*b.y+a.z*b.z<0?-t:t);return norm({a.w*(1-t)+b.w*s,a.x*(1-t)+b.x*s,a.y*(1-t)+b.y*s,a.z*(1-t)+b.z*s});}
