#include "aircraft.h"
#include <memory>

namespace {
const Mat silver(0xe4e3de,.34f,.675f,1,1), satin(0xc5c6c3,.42f,.6f,1,1),
          bright(0xf1f1ef,.24f,.78f,1,1), navy(0x102943,.35f,.23f,1,1),
          red(0xea3326,.39f,.17f,1,1), yellow(0xffbf09,.35f,.14f,1,1),
          white(0xfff8e4,.43f,.13f), olive(0x465033,.64f,.08f,1,1),
          gray(0xb4bbb3,.59f,.16f,1,1), orange(0xf56817,.42f,.08f,1,1),
          slate(0x556c78,.54f,.13f,1,1), storm(0x364854,.61f,.1f,1,1),
          rubber(0x1e2224,.8f,.03f), gunmetal(0x32383d,.52f,.56f,1,1),
          exhaust(0x6a4836,.57f,.55f,1,1), soot(0x372f2a,.81f,.15f),
          black(0x101419), seam(0x828684,.45f,.37f), deep(0x242b2e),
          glass(0x74b9ce,.1f,.08f,.48f,2), amber(0xf7ad2a,.3f,.1f,1,3);

Mat tint(Mat m, float factor) {
    m.color *= factor;
    return m;
}

// No frame-dependent random numbers in the finish. Individual sheets have
// slightly different oxide levels and roughness.
Mat sheet(Mat m, unsigned id) {
    unsigned v=(id^19440817u)*2654435761u;
    m.color *= .9f+.18f*float(v>>24)/255.f;
    m.rough += (float((v>>16)&255u)-128.f)*.00053f;
    return m;
}

struct Surface {
    V p,n;
    Surface raised(float h) const {return {p+n*h,n};}
};

void patch(Mesh& m,Surface a,Surface b,Surface c,Surface d,Mat paint) {
    if(dot(cross(b.p-a.p,d.p-a.p),a.n)<0) std::swap(b,d);
    m.vert(a.p,a.n,paint); m.vert(b.p,b.n,paint); m.vert(c.p,c.n,paint);
    m.vert(a.p,a.n,paint); m.vert(c.p,c.n,paint); m.vert(d.p,d.n,paint);
}

void ribbon(Mesh& m,Surface a,Surface b,float w,Mat paint) {
    const V v = unit(cross(b.p-a.p,a.n+b.n))*(w*.5f);
    patch(m,{a.p-v,a.n},{b.p-v,b.n},{b.p+v,b.n},{a.p+v,a.n},paint);
}

void disc(Mesh& m, Surface a,float r,Mat paint,int segments=8) {
    V x=unit(cross(a.n,fabsf(a.n.z)>.85f?Y:Z))*r,y=cross(a.n,x);
    V u=x;
    for(int i=1;i<=segments;i++) {
        V v=x*cosf(2*PI*i/segments)+y*sinf(2*PI*i/segments);
        m.vert(a.p,a.n,paint);m.vert(a.p+u,a.n,paint);m.vert(a.p+v,a.n,paint);
        u=v;
    }
}

void append(Mesh& m,const Mesh& source) {
    m.v.insert(m.v.end(),source.v.begin(),source.v.end());
    m.trans.insert(m.trans.end(),source.trans.begin(),source.trans.end());
}

struct Hinge {
    Mesh mesh;
    V pivot{}, direction=X;
    void appendTo(Mesh& dst,float angle) const {
        if(fabsf(angle)<.0001f) { append(dst,mesh); return; }
        Q rotation=axis(direction,angle);
        V offset=pivot-rotation*pivot;
        auto move=[&](const std::vector<Vertex>& src) {
            for(const auto& v:src) dst.vert(rotation*v.p+offset,rotation*v.n,v.m);
        };
        move(mesh.v); move(mesh.trans);
    }
};

// A parametric cambered airfoil, measured from the leading edge. The distinct
// planforms share the same construction machinery and hinge definitions.
struct Foil {
    Type type;
    bool tail;
    float sign, span;
    Foil(Type t,bool isTail,float side):type(t),tail(isTail),sign(side) {
        span=tail?(t==Manta?3.43f:t==Viper?2.16f:2.37f):(t==Manta?9.3f:t==Viper?5.3f:5.7f);
    }
    float hinge() const { return tail?.61f:.73f; }
    float root() const { return tail?0.f:.106f; }
    float outboard() const {return type==Kestrel?.87f:.94f;}
    // For the rounded tip, chord contracts as an ellipse. The aileron ends
    // just inboard of it so the entire physical hinge remains straight.
    void shape(float t,float& front,float& chord,float& z) const {
        float end=outboard();
        float s=std::min(t,end);
        if(tail) {
            if(type==Kestrel) { front=-3.48f-.65f*s; chord=1.87f-.79f*s; z=.195f+.055f*s; }
            if(type==Viper) { front=-3.18f-.68f*s; chord=1.80f-.8f*s; z=.23f+.16f*s; }
            if(type==Manta) { front=-5.0f-.31f*s; chord=2.54f-.62f*s; z=.28f+.14f*s; }
        } else {
            if(type==Kestrel) { front=1.40f-.72f*s; chord=2.98f-1.68f*s; z=-.364f+.42f*s; }
            if(type==Viper) { front=1.47f-.94f*s; chord=2.78f-1.55f*s; z=-.348f+.39f*s; }
            if(type==Manta) { front=1.95f-.97f*s; chord=4.26f-2.54f*s; z=-.36f+.48f*s; }
        }
        if(t>end) {
            float u=(t-end)/(1-end);
            float e=type==Kestrel?sqrtf(std::max(.0001f,1-u*u)):(1.f-(type==Manta?.23f:.115f)*u);
            front-=chord*(1-e)*.56f;
            chord*=e;
        }
    }
    float height(float u,float face) const {
        float z=.2969f*sqrtf(u)-.126f*u-.3516f*u*u+.2843f*u*u*u-.1015f*u*u*u*u;
        return (.096f*u*(1-u)*(tail?.16f:1.f))+face*z*(tail?.55f:.665f);
    }
    V point(float t,float u,float face) const {
        float f=0,c=0,z=0;
        shape(t,f,c,z);
        return {sign*span*t,f-c*u,z+c*height(u,face)};
    }
    V center(float t) const {
        return point(t,hinge(),0);
    }
    Surface skin(float t,float u,float face,float offset=0) const {
        V dx=point(std::min(1.f,t+.001f),u,face)-point(std::max(0.f,t-.001f),u,face);
        V dy=point(t,std::max(.0001f,u-.001f),face)-point(t,std::min(1.f,u+.001f),face);
        V n=unit(cross(dx,dy),Z)*(sign*face);
        if(u<.0001f) n=Y;
        return Surface{point(t,u,face),n}.raised(offset);
    }
    // Project painted shapes onto the exact airfoil with a local offset.
    Surface paint(float x,float y,float face,float offset) const {
        float t=x/span;
        float f=0,c=0,z=0;
        shape(t,f,c,z);
        return skin(t,clamp((f-y)/c,.01f,.985f),face,offset);
    }
    Mat finish(float t,float u,float face) const {
        if(type==Kestrel) {
            if(tail && t>=.855f) return red;
            if(tail && t>=.818f) return white;
            if(!tail && t>=.895f) return navy;
            if(!tail && t>=.87f) return yellow;
            if(!tail && t>=.85f) return navy;
            if(u>hinge()) return t<.53f?satin:silver;
            if(u<.084f) return satin;
            return silver;
        }
        if(face<0) return gray;
        if(type==Viper) return u<.067f?tint(olive,.83f):olive;
        return sinf(17*t+4*u)+.7f*sinf(8*u-6*t)>0?storm:slate;
    }
};

// Compass rose and opposing diamond. Split long triangles at intermediate
// radii so their painted edges follow the wing crown.
void emblem(Mesh& m,const Foil& w,float x,float y,float radius,float face) {
    auto sample=[&](float a,float r,float h) {
        return w.paint(x+sinf(a)*radius*r,y+cosf(a)*radius*r,face,h);
    };
    bool friendly=w.type==Kestrel;
    int n=friendly?48:4;
    for(int i=0;i<n;i++) {
        float a=2*PI*i/n,b=2*PI*(i+1)/n;
        for(int j=0;j<5;j++) {
            float s=j*.225f,t=j==4?1.f:s+.225f;
            auto p=[&](float theta,float s0) {
                if(friendly) return sample(theta,s0,.006f);
                return w.paint(x+.84f*radius*s0*sinf(theta),y+radius*s0*cosf(theta),face,.009f);
            };
            patch(m,p(a,s),p(b,s),p(b,t),p(a,t),friendly?(j==4?white:navy):(j==4?black:orange));
        }
    }
    if(!friendly) return;
    for(int i=0;i<16;i++) {
        float a=PI*i/8,b=a+PI/8;
        auto size=[](int k){ return (k&1)?.225f:(k&2)?.54f:.84f; };
        for(int j=0;j<3;j++) {
            float s=j/3.f,t=(j+1)/3.f;
            patch(m,sample(a,s*size(i),.011f),sample(b,s*size(i+1),.011f),
                  sample(b,t*size(i+1),.011f),sample(a,t*size(i),.011f),i&1?white:Mat(0xc8d7e1));
        }
    }
    disc(m,w.paint(x,y,face,.014f),radius*.095f,navy,14);
}

// Stencilled squadron number composed from clipped, square-ended strokes.
template<class Map> void number(Mesh& m, Map at, Mat paint) {
    auto bar=[&](float x,float y,float w,float h,float shift=0.f) {
        int n=(int)ceilf(h*8);
        for(int i=0;i<n;i++) {
            float a=float(i)/n,b=float(i+1)/n;
            patch(m,at(x+shift*a,y+h*a),at(x+w+shift*a,y+h*a),
                  at(x+w+shift*b,y+h*b),at(x+shift*b,y+h*b),paint);
        }
    };
    bar(-.70f,.105f,.155f,.79f);bar(-.23f,.105f,.155f,.79f);
    bar(-.62f,0,.47f,.15f);bar(-.62f,.85f,.47f,.15f);
    bar(.085f,.84f,.59f,.16f);bar(.16f,0,.18f,.85f,.335f);
}

struct Airframe {
    Type type;
    int lod;
    bool nearView, full, twin;
    Mesh parts[Parts], rockets[8];
    Hinge flap[2],aileron[2],elevator[2],rudder[2];

    Airframe(Type t,int quality);
    void foil(bool tail,int side);
    void wingDetail(Mesh& m,const Foil& w,int side);
    void fin(int index,float x);
    void tubeBody();
    void engine(int side);
    void cockpit();
    void rails(int side);
};

void Airframe::foil(bool tail,int side) {
    Foil w(type,tail,side?1.f:-1.f);
    Mesh& fixed=parts[tail?Tail:side?Right:Left];
    float root=w.root(),start=tail?.095f:.153f,end=w.outboard(),h=w.hinge();
    Hinge& first=tail?elevator[side]:flap[side];
    first.pivot=w.center(start);
    first.direction=unit(w.center(end)-first.pivot)*w.sign;
    if(!tail) {
        aileron[side].pivot=w.center(.53f);
        aileron[side].direction=first.direction;
    }
    std::vector<float> spans{root,start,.53f,end,.985f,1};
    std::vector<float> chord{0,.23f,h,1};
    if(full) {
        spans.insert(spans.end(),{.25f,.40f,.69f,.818f,.85f,.855f,.895f,.958f,.996f});
        chord={0,.028f,.084f,.21f,.4f,.55f,h,.91f,1};
    }
    if(nearView) {
        spans.insert(spans.end(),{.31f,.464f,.585f,.762f,.932f});
        chord={0,.006f,.028f,.057f,.084f,.123f,.185f,.234f,.33f,.42f,.51f,.62f,h,.82f,.91f,.974f,1};
    }
    std::sort(spans.begin(),spans.end());
    for(size_t j=1;j<spans.size();j++) {
        float a=spans[j-1],b=spans[j];
        float t=(a+b)*.5f;
        bool active=t>start && t<end;
        Hinge& control=(tail || t<.53f)?first:aileron[side];
        for(size_t k=1;k<chord.size();k++) {
            float u=chord[k-1],v=chord[k];
            bool moving=active && u>=h;
            Mesh& section=moving?control.mesh:fixed;
            float x0=moving && (a==start || a==.53f)?a+.0015f:a;
            float x1=moving && (b==end || b==.53f)?b-.0015f:b;
            if(moving && u==h) u+=.005f;
            if(active && v==h) v-=.004f;
            for(float face:{1.f,-1.f}) {
                Mat mat=w.finish(t,(u+v)*.5f,face);
                if(nearView) mat=sheet(mat,unsigned(41*j+k/3));
                patch(section,w.skin(x0,u,face),w.skin(x1,u,face),
                              w.skin(x1,v,face),w.skin(x0,v,face),mat);
                if(nearView && (v==.084f || v==.33f || v==.62f || v==.91f)) {
                    ribbon(section,w.skin(x0,v,face,.002f),w.skin(x1,v,face,.002f),
                           tail?.013f:.017f,type==Kestrel?seam:deep);
                }
                if(nearView && (j%2 || b==.53f || b==.818f) && b<.99f) {
                    ribbon(section,w.skin(x1,u,face,.002f),w.skin(x1,v,face,.002f),
                           tail?.011f:.013f,type==Kestrel?seam:deep);
                }
            }
            if(full) {
                if(x1==1 || (moving && b!=x1))
                    section.quad(w.point(x1,u,1),w.point(x1,v,1),w.point(x1,v,-1),w.point(x1,u,-1),gunmetal);
                if(moving && x0!=a)
                    section.quad(w.point(x0,u,1),w.point(x0,u,-1),w.point(x0,v,-1),w.point(x0,v,1),deep);
                if(moving && chord[k-1]==h)
                    section.quad(w.point(x0,u,1),w.point(x1,u,1),w.point(x1,u,-1),w.point(x0,u,-1),black);
                if(active && chord[k]==h)
                    section.quad(w.point(x0,v,-1),w.point(x1,v,-1),w.point(x1,v,1),w.point(x0,v,1),gunmetal);
                if(v==1)
                    section.quad(w.point(x0,v,1),w.point(x1,v,1),w.point(x1,v,-1),w.point(x0,v,-1),seam);
            }
        }
        if(active && nearView) {
            for(float face:{-1.f,1.f}) {
                ribbon(fixed,w.skin(a,h-.008f,face,.002f),w.skin(b,h-.008f,face,.002f),.022f,deep);
                int count=int((b-a)*w.span/.06f);
                for(int i=0;i<count;i++) {
                    float t0=mix(a,b,(i+.5f)/count);
                    disc(fixed,w.skin(t0,h-.028f,face,.002f),.0085f,gunmetal,4);
                    disc(fixed,w.skin(t0,.35f,face,.002f),.006f,seam,4);
                }
            }
        }
    }
    if(nearView) {
        for(float t:{.185f,.48f,.584f,.819f}) {
            V p=w.center(t);
            fixed.tube(p-X*.038f,p+X*.038f,tail?.041f:.082f,gunmetal,8);
        }
        if(!tail) {
            Mesh& tab=aileron[side].mesh;
            patch(tab,w.skin(.64f,.9f,1,.003f),w.skin(.757f,.9f,1,.003f),w.skin(.757f,1,1,.003f),w.skin(.64f,1,1,.003f),satin);
            tab.tube(w.point(.647f,.872f,1),w.point(.647f,.966f,1)+Z*.025f,.012f,deep,5);
        }
    }
    if(full && !tail) wingDetail(fixed,w,side);
}

void Airframe::wingDetail(Mesh& m,const Foil& w,int side) {
    if(type==Kestrel) {
        for(float face:{1.f,-1.f}) {
            if(side==0) emblem(m,w,3.98f,.18f,.554f,face);
            else number(m,[&](float x,float y){return w.paint(3.92f+x,.924f*y-.34f,face,.008f);},navy);
        }
    } else {
        for(float face:{1.f,-1.f}) emblem(m,w,w.span*.691f,twin?.30f:.121f,twin?.795f:.505f,face);
    }
    V light=w.point(.99f,.35f,0);
    m.ball(light,{.044f,.117f,.062f},Mat(side?0x28eb7d:0xff2e1a,.1f,.1f,1,3),8);
    if(!twin) for(int gun=side;gun<(type==Kestrel?4:2);gun+=2) {
        V muzzle=gunMount(gun);
        m.tube(muzzle-Y*.37f,muzzle-Y*.166f,.066f,gunmetal,8);
        m.tube(muzzle-Y*.18f,muzzle,.038f,exhaust,8);
        m.tube(muzzle,muzzle+Y*.002f,.025f,black,8);
        if(nearView) {
            float t=fabsf(muzzle.x)/w.span;
            patch(m,w.skin(t-.008f,.42f,-1,.003f),w.skin(t+.008f,.42f,-1,.003f),
                    w.skin(t+.008f,.494f,-1,.003f),w.skin(t-.008f,.494f,-1,.003f),black);
            for(float face:{1.f,-1.f}) {
                for(int j=0;j<3;j++) {
                    float u=.055f*j,v=u+.055f;
                    patch(m,w.skin(t-.015f,u,face,.003f),w.skin(t+.015f,u,face,.003f),
                            w.skin(t+.015f,v,face,.003f),w.skin(t-.015f,v,face,.003f),sheet(soot,j));
                }
            }
        }
    }
    if(!nearView) return;
    if(side==0) {
        V pit=w.point(.825f,0,1);
        m.tube(pit-Y*.08f,pit+Y*.53f,.026f,navy);
        m.tube(pit+Y*.52f,pit+Y*.82f,.015f,bright);
        m.tube(pit+Y*.54f,pit+Y*.61f,.017f,red);
    }
    for(float t:{.25f,.4f,.464f,.585f,.762f,.818f}) {
        for(int i=1;i<20;i++) {
            disc(m,w.skin(t-.004f,.084f+i*.031f,1,.003f),.007f,deep,4);
        }
    }
    for(float t:{.248f,.404f,.47f,.795f}) {
        Surface cell=w.skin(t,.277f,1,.003f);
        disc(m,cell,.088f,deep,14);
        disc(m,cell.raised(.002f),.075f,type==Kestrel?satin:olive,14);
        disc(m,cell.raised(.005f),.022f,gunmetal,6);
    }
    // Non-slip walkways, safety stencils and ammunition hatches.
    for(int i=0;i<8;i++) {
        float u=.23f+.062f*i,v=u+.062f;
        patch(m,w.skin(.13f,u,1,.003f),w.skin(.19f,u,1,.003f),w.skin(.19f,v,1,.003f),w.skin(.13f,v,1,.003f),sheet(gunmetal,i));
        ribbon(m,w.skin(.19f,u,1,.004f),w.skin(.19f,v,1,.004f),.023f,yellow);
        if(i%2==0) ribbon(m,w.skin(.136f,u+.031f,1,.004f),w.skin(.181f,u+.031f,1,.004f),.015f,seam);
    }
    for(float t:{.32f,.423f}) {
        auto slot=[&](float x,float y){return w.skin(t+x,.47f+y,1,.003f);};
        patch(m,slot(0,0),slot(.074f,0),slot(.074f,.131f),slot(0,.131f),gunmetal);
        patch(m,w.skin(t+.002f,.474f,1,.005f),w.skin(t+.072f,.474f,1,.005f),
                w.skin(t+.072f,.597f,1,.005f),w.skin(t+.002f,.597f,1,.005f),type==Kestrel?satin:olive);
        for(float x:{.007f,.067f}) {
            for(float y:{.48f,.59f}) disc(m,w.skin(t+x,y,1,.007f),.013f,deep,4);
        }
        ribbon(m,w.skin(t+.019f,.49f,1,.009f),w.skin(t+.055f,.49f,1,.009f),.03f,red);
        for(int i=0;i<3;i++) {
            float u=.51f+i*.012f;
            ribbon(m,w.skin(t+.019f,u,1,.009f),w.skin(t+.039f,u,1,.009f),.012f,gunmetal);
        }
    }
    for(int i=0;i<23;i++) {
        float t=.82f+i*.0069f;
        disc(m,w.skin(t,.09f+(.04f*sinf(i*117.f)),1,.004f),.006f+.007f*(i%3),silver,4);
    }
}

void Airframe::fin(int index,float x) {
    Mesh& fixed=parts[Tail];
    Hinge& hinge=rudder[index];
    float hingeY=twin?-6.966f:type==Viper?-4.64f:-5.15f;
    float base=twin?-.19f:.069f;
    float height=twin?2.36f:type==Viper?2.01f:1.75f;
    float rake=twin?-.27f:type==Viper?-.49f:-.27f;
    hinge.pivot={x,hingeY,base};
    hinge.direction={0,rake,height};
    auto pick=[&](float t,float u,float side) {
        float chord=(twin?1.95f:type==Viper?2.01f:2.31f)*(1-(type==Kestrel?.59f:.41f)*t);
        if(t>.85f && type!=Viper) chord*=sqrtf(std::max(.0001f,1-powf((t-.85f)/.15f,2)));
        float thickness=sqrtf(u)*(1-u)*.102f*chord;
        return V{x+side*thickness,hingeY+rake*t+chord*(.74f-u),base+t*height};
    };
    auto skin=[&](float t,float u,float side,float d=0.f) {
        V p=pick(t,u,side);
        V du=pick(t,std::min(1.f,u+.001f),side)-pick(t,std::max(0.f,u-.001f),side);
        V dt=pick(t+.001f,u,side)-pick(t-.001f,u,side);
        return Surface{p,unit(cross(dt,du),X)*side}.raised(d);
    };
    std::vector<float> spans{0,.32f,.68f,.803f,.861f,.942f,1};
    std::vector<float> chord{0,.20f,.508f,.74f,1};
    if(full) {
        spans={0,.12f,.25f,.37f,.48f,.65f,.68f,.803f,.84f,.861f,.91f,.952f,.986f,.997f,1};
        chord={0,.028f,.105f,.205f,.408f,.64f,.74f,.91f,1};
    }
    for(float side:{-1.f,1.f}) {
        for(size_t j=1;j<spans.size();j++) {
            float a=spans[j-1],b=spans[j];
            for(size_t k=1;k<chord.size();k++) {
                float u=chord[k-1],v=chord[k];
                bool rud=u>=.74f;
                Mesh& dst=rud?hinge.mesh:fixed;
                if(u==.74f) u+=.005f;
                if(v==.74f) v-=.005f;
                Mat paint=twin?slate:type==Viper?olive:silver;
                if(type==Kestrel) {
                    if(a>=.65f && a<.84f) paint=white;
                    if(a>=.68f && a<.803f) paint=red;
                    if(a>=.84f) paint=navy;
                }
                patch(dst,skin(a,u,side),skin(b,u,side),skin(b,v,side),skin(a,v,side),sheet(paint,unsigned(j*7+k/3)));
                if(nearView && (b==.25f || b==.48f || b==.65f))
                    ribbon(dst,skin(b,u,side,.002f),skin(b,v,side,.002f),.006f,seam);
                if(nearView && (u>.74f && u<.8f))
                    ribbon(dst,skin(a,u,side,.002f),skin(b,u,side,.002f),.011f,deep);
                if(type==Viper && b==1 && side>0)
                    dst.quad(pick(1,u,1),pick(1,u,-1),pick(1,v,-1),pick(1,v,1),olive);
            }
        }
        if(!full) continue;
        if(twin) {
            for(int i=0;i<8;i++) {
                float u=.10f+i*.078f,v=u+.078f;
                auto top=[](float x0){return .67f-fabsf(x0-.412f)*.48f;};
                patch(fixed,skin(top(u),u,side,.005f),skin(top(v),v,side,.005f),
                            skin(top(v)-.092f,v,side,.005f),skin(top(u)-.092f,u,side,.005f),white);
            }
        } else if(type==Viper) {
            for(float b:{.36f,.55f}) {
                for(int i=0;i<8;i++) {
                    float u=.02f+i*.09f,v=u+.09f;
                    patch(fixed,skin(b+.35f*u,u,side,.004f),skin(b+.35f*v,v,side,.004f),
                                skin(b+.35f*v+.082f,v,side,.004f),skin(b+.35f*u+.082f,u,side,.004f),white);
                }
            }
        } else {
            number(fixed,[&](float a,float b){return skin(.311f+b*.216f,.425f-side*a*.241f,side,.004f);},navy);
        }
    }
    if(nearView) {
        fixed.ball(pick(.996f,.4f,1),{.032f,.062f,.032f},amber,8);
        for(float t:{.214f,.626f,.889f}) {
            V p=pick(t,.74f,0);
            fixed.tube(p-Z*.05f,p+Z*.05f,.042f,gunmetal,7);
        }
    }
}

// Fore-aft stations carry horizontal radius, vertical radius and the height
// of their center. Vertex normals also account for the rise of the tail.
struct Station { float y,rx,rz,z; };
Surface ring(Station c,Station a,Station b,float angle,V offset={}) {
    float x=sinf(angle),z=cosf(angle);
    V tangent={c.rx*z,0,-c.rz*x};
    V slope={(b.rx-a.rx)*x,b.y-a.y,(b.rz-a.rz)*z+b.z-a.z};
    return {offset+V{c.rx*x,c.y,c.z+c.rz*z},unit(cross(tangent,slope),Z)};
}

void Airframe::tubeBody() {
    // All models keep their own station sets to preserve silhouette and
    // volume even when the more distant meshes shed the fittings.
    std::vector<Station> rows;
    if(type==Kestrel) rows={
        {-5.75f,.012f,.02f,.174f},{-5.62f,.095f,.109f,.172f},{-5.19f,.171f,.196f,.154f},
        {-4.33f,.222f,.28f,.124f},{-3.63f,.289f,.379f,.095f},{-3.34f,.321f,.416f,.08f},
        {-3.25f,.33f,.426f,.075f},{-2.95f,.362f,.463f,.066f},{-2.86f,.371f,.473f,.063f},
        {-2.18f,.45f,.54f,.042f},{-1.6f,.524f,.601f,.018f},{-1.08f,.578f,.643f,.004f},
        {-.47f,.607f,.673f,-.004f},{.104f,.622f,.694f,-.014f},{.74f,.625f,.689f,-.015f},
        {1.28f,.601f,.669f,-.007f},{1.78f,.563f,.628f,.002f},{1.956f,.548f,.611f,.004f},
        {2.008f,.544f,.606f,.004f},{2.24f,.531f,.581f,.005f},
        {2.31f,.523f,.573f,.004f},{2.68f,.471f,.508f,.003f},{2.76f,.427f,.466f,.003f},
        {2.765f,.026f,.027f,0}};
    if(type==Viper) rows={
        {-5.45f,.015f,.04f,.179f},{-5.22f,.122f,.185f,.16f},{-4.1f,.225f,.315f,.107f},
        {-3.34f,.295f,.425f,.091f},{-2.59f,.373f,.538f,.085f},{-1.93f,.459f,.61f,.07f},
        {-1.35f,.501f,.693f,.067f},{-.76f,.546f,.747f,.044f},{.26f,.559f,.726f,.032f},
        {.89f,.585f,.69f,-.023f},{1.28f,.594f,.65f,-.014f},{1.57f,.633f,.662f,.012f},
        {2.31f,.635f,.664f,.009f},{2.59f,.591f,.623f,.008f},{2.68f,.492f,.523f,.003f},
        {2.69f,.026f,.027f,0}};
    if(twin) rows={
        {-7.8f,.026f,.061f,.186f},{-7.37f,.19f,.225f,.176f},{-6.44f,.314f,.39f,.154f},
        {-5.0f,.445f,.538f,.129f},{-3.97f,.54f,.662f,.094f},{-2.5f,.688f,.794f,.05f},
        {-1.3f,.756f,.894f,.03f},{-.49f,.817f,.929f,.023f},{.6f,.851f,.943f,.03f},
        {1.46f,.845f,.948f,.031f},{2.29f,.819f,.928f,.028f},{3.29f,.788f,.902f,.025f},
        {4.19f,.756f,.837f,.021f},{4.78f,.694f,.768f,.018f},{5.26f,.578f,.639f,.006f},
        {5.69f,.413f,.427f,0},{5.92f,.234f,.246f,0},{5.978f,.036f,.039f,0}};
    const int steps=nearView?36:full?20:9;
    auto vertex=[&](int i,float angle) {
        return ring(rows[i],rows[std::max(0,i-1)],rows[std::min(int(rows.size())-1,i+1)],angle);
    };
    for(int i=1;i<int(rows.size());i++) {
        float y=rows[i-1].y;
        Mesh& m=parts[y<(twin?-5.f:-3.34f)?Tail:(!twin && y>=1.28f)?Engine:Body];
        for(int j=0;j<steps;j++) {
            float a=2*PI*j/steps,b=2*PI*(j+1)/steps;
            float nz=cosf((a+b)*.5f);
            Mat paint=silver;
            if(type==Kestrel) {
                if(nz>.44f && y>=-3.34f) paint=navy;
                if(nz<-.76f) paint=satin;
                if(y>=-3.34f && y< -2.86f) paint=y==-3.25f?red:white;
                if(y>=1.956f) paint=y<2.008f?gunmetal:yellow;
            } else if(type==Viper) {
                paint=nz<-.29f?gray:olive;
                if(y>=2.31f) paint=orange;
            } else {
                paint=nz<-.39f?gray:sinf(y*1.72f+3*nz)>0?storm:slate;
                if(y>=4.19f) paint=full?glass:storm;
            }
            if(!twin && i==int(rows.size())-1) paint=black;
            if(twin && !full && y>=4.19f) paint=storm;
            Surface p=vertex(i-1,a),q=vertex(i-1,b),r=vertex(i,b),s=vertex(i,a);
            patch(m,p,q,r,s,sheet(paint,unsigned(i*9+j/5)));
            if(twin && full && y>=4.19f) {
                if(j%(steps/8)==0) m.tube(p.p,s.p,.022f,slate,5);
                if(i==13 || i==15 || i==17) m.tube(s.p,r.p,.024f,slate,5);
            } else if(nearView) {
                ribbon(m,p.raised(.002f),q.raised(.002f),.008f,type==Kestrel?seam:deep);
                if(j%5==1) ribbon(m,p.raised(.002f),s.raised(.002f),.008f,seam);
                if(type==Kestrel && (j==6 || j==30) && y>=-2.86f && y<1.956f)
                    ribbon(m,p.raised(.004f),s.raised(.004f),.017f,yellow);
                if(i%2==0) disc(m,p.raised(.004f),.009f,deep,4);
                if(type==Kestrel && y>1.2f && y<2.6f && nz>.76f && (j==1 || j==34)) {
                    for(int k=0;k<4;k++) {
                        V n=unit(p.n+q.n);
                        V point=mix(mix(p.p,q.p,.5f),mix(s.p,r.p,.5f),(k+.47f)/4);
                        disc(m,{point+n*.006f,n},.008f,deep,6);
                        disc(m,{point+n*.007f,n},.004f,satin,5);
                    }
                }
            }
        }
    }
    if(!full) return;
    if(type==Kestrel) {
        for(float side:{-1.f,1.f}) number(parts[Body],[&](float x,float z) {
            float y=-2.21f+side*x*.838f;
            int k=8;
            while(rows[k+1].y<y) ++k;
            float t=(y-rows[k].y)/(rows[k+1].y-rows[k].y);
            float a=side*acosf(clamp((z-.5f)*.893f,-1,1));
            Surface p=vertex(k,a),q=vertex(k+1,a);
            return Surface{mix(p.p,q.p,t),unit(mix(p.n,q.n,t))}.raised(.006f);
        },white);
    }
    Mesh& m=parts[Body];
    if(nearView) {
        m.tube({0,-1.69f,.54f},{0,-1.81f,1.43f},.027f,navy,7);
        m.tube({0,-1.66f,.6f},{0,-1.8f,1.4f},.015f,satin,6);
        m.ball({0,-1.81f,1.43f},{.032f,.042f,.037f},white,7);
        V end=twin?V{-2.82f,-6.76f,1.96f}:type==Viper?V{0,-4.95f,1.89f}:V{0,-5.27f,1.723f};
        m.tube({0,-1.81f,1.43f},end,.006f,black,4);
        if(twin) {
            m.box({0,4.52f,-.368f},{1.17f,.74f,.14f},deep);
            m.ball({0,4.63f,.061f},{.17f,.21f,.206f},exhaust,10);
            m.tube({-.41f,4.55f,-.29f},{-.41f,5.25f,-.28f},.032f,gunmetal);
        }
    }
    for(float side:{-1.f,1.f}) {
        // Curved fairing along the root. The same rail on the body becomes
        // the attachment line for the exposed main spar after separation.
        Foil w(type,false,side);
        Mesh& root=parts[side<0?Left:Right];
        V prev[4]{};
        Surface previous[6]{};
        for(int i=0;i<=16;i++) {
            float u=.02f+.98f*i/16;
            V p=w.point(.171f,u,1);
            V q=w.point(.171f,u,-1);
            V shoulder={side*(twin?.655f:.44f),p.y,p.z+.22f};
            V lip={side*(twin?.8f:.638f),p.y,p.z+.035f};
            V belly={side*(twin?.45f:.184f),p.y,q.z-.043f};
            V next[]={shoulder,lip,p,q};
            Surface edge[6]{};
            for(int j=0;j<=5;j++) {
                float t=j/5.f;
                V left=mix(shoulder,lip,t);
                V right=mix(lip,p,t);
                V normal=unit(cross(right-left,side*Y));
                edge[j]={mix(left,right,t),unit(mix(normal,w.skin(.171f,u,1).n,t*t))};
            }
            if(i) {
                for(int j=0;j<5;j++) {
                    Mat paint=type==Kestrel?satin:twin?storm:olive;
                    patch(root,previous[j],edge[j],edge[j+1],previous[j+1],paint);
                }
                if(nearView) ribbon(root,previous[4].raised(.003f),edge[4].raised(.003f),.009f,seam);
                V last={belly.x,prev[3].y,prev[3].z-.043f};
                if(side>0) root.quad(last,prev[3],q,belly,satin); else root.quad(last,belly,q,prev[3],satin);
            }
            for(int j=0;j<6;j++) previous[j]=edge[j];
            for(int j=0;j<4;j++) prev[j]=next[j];
        }
    }
}

float propY(Type type){return type==Manta?2.827f:type==Viper?2.797f:2.87f;}

void Airframe::engine(int index) {
    Mesh& m=parts[index?Engine2:Engine];
    V hub=twin?V{index?3.65f:-3.65f,0,0}:V{};
    float nose=propY(type);
    Mat color=type==Kestrel?yellow:orange;
    int steps=nearView?32:full?18:8;
    if(twin) {
        Station r[]={{-2.37f,.03f,.05f,-.21f},{-1.96f,.32f,.35f,-.16f},
                    {-.93f,.51f,.54f,-.074f},{.16f,.63f,.69f,-.031f},
                    {.93f,.672f,.728f,0},{1.34f,.688f,.715f,.012f},
                    {1.88f,.706f,.729f,0},{2.19f,.702f,.721f,0},
                    {2.56f,.667f,.692f,0},{2.67f,.569f,.596f,0},
                    {2.68f,.055f,.061f,0}};
        for(int i=1;i<11;i++) for(int j=0;j<steps;j++) {
            float a=2*PI*j/steps,b=2*PI*(j+1)/steps;
            Mat paint=i==10?black:i>=8?orange:cosf(a)<-.28f?gray:slate;
            auto at=[&](int k,float t){return ring(r[k],r[std::max(0,k-1)],r[std::min(10,k+1)],t,hub);};
            patch(m,at(i-1,a),at(i-1,b),at(i,b),at(i,a),paint);
            if(nearView) ribbon(m,at(i-1,a).raised(.002f),at(i-1,b).raised(.002f),.011f,deep);
        }
    }
    // Turn the spinner with an elliptical meridian and keep a dark gap at
    // the backplate so an individual blade can visually enter the hub.
    m.tube(hub+Y*(nose-.185f),hub+Y*(nose+.035f),.248f,gunmetal,steps);
    float radius=twin?.372f:.308f;
    float length=(type==Kestrel?3.45f:type==Viper?3.35f:3.47f)-nose;
    auto spinner=[&](float a,float t) {
        V d={sinf(a),0,cosf(a)};
        V p=hub+Y*(nose+length*sinf(t))+d*(radius*cosf(t));
        return Surface{p,unit(d*(length*cosf(t))+Y*(radius*sinf(t)))};
    };
    int rows=nearView?9:full?5:3;
    for(int j=0;j<steps;j++) {
        float a=2*PI*j/steps,b=2*PI*(j+1)/steps;
        for(int i=0;i<rows;i++) {
            float s=PI*.5f*i/rows,t=PI*.5f*(i+1)/rows;
            patch(m,spinner(a,s),spinner(b,s),spinner(b,t),spinner(a,t),i==0?gunmetal:color);
        }
        if(nearView && j%2==0) disc(m,spinner(a,.235f).raised(.003f),.012f,deep,5);
    }
    if(!full) return;
    if(type==Kestrel) {
        // Rounded chin intake, dark mouth and internal vanes.
        m.ball({0,2.087f,-.531f},{.31f,.654f,.223f},silver,14);
        m.ball({0,2.597f,-.596f},{.211f,.141f,.112f},black,12);
        for(int i=-2;i<=2;i++) m.tube({i*.065f,2.737f,-.674f},{i*.065f,2.737f,-.521f},.009f,gunmetal,5);
    } else {
        for(int i=0;i<10;i++) {
            V d={sinf(.2f*PI*i),0,cosf(.2f*PI*i)};
            m.tube(hub+Y*2.7f+d*.229f,hub+Y*2.7f+d*(twin?.531f:.458f),.055f,gunmetal,6);
        }
    }
    if(!nearView) return;
    for(float side:{-1.f,1.f}) {
        if(type==Kestrel) {
            for(int i=0;i<6;i++) {
                V stack={side*(.583f-.018f*i),1.436f+i*.134f,.133f};
                V end=stack+V{side*.109f,-.097f,.043f};
                m.tube(stack-X*(side*.036f),end,.057f,exhaust);
                m.tube(end,end+V{side*.004f,-.004f,.003f},.044f,black);
            }
            // Matte streaks taper down the side behind the manifold.
            for(int i=0;i<5;i++) {
                float z=.084f+.03f*i;
                float y=1.382f;
                V a={side*(.61f-z*z*.714f),y,z};
                V b={side*(.642f-z*z*.714f),.31f-.227f*sinf(i*13.4f),z-.049f};
                ribbon(parts[Body],{a,side*X},{b,side*X},.021f,Mat(0x291e18,.79f,.17f,.27f));
            }
        } else {
            for(int i=0;i<5;i++) {
                float y=twin?1.26f:1.55f;
                V p=hub+V{side*(twin?.664f:.583f),y,-.24f+.125f*i};
                m.tube(p,p+V{side*.086f,-.224f,-.016f},.056f,exhaust,7);
            }
        }
        m.ball(hub+V{side*(twin?.677f:.547f),1.96f,-.209f},{.028f,.154f,.054f},gunmetal,8);
    }
}

void Airframe::cockpit() {
    Mesh& m=parts[Body];
    V offset=twin?V{0,2.02f,.291f}:V{};
    float size=twin?1.42f:1.f;
    // The cockpit sill is tangent to the cross sections. On the Viper the
    // ridge of the hood is deliberately faceted.
    Station canopy[]={{-1.58f,.045f,.084f,.605f},{-1.38f,.252f,.286f,.601f},
                  {-1.09f,.367f,.516f,.591f},{-.756f,.418f,.655f,.588f},
                  {-.432f,.434f,.711f,.586f},{-.081f,.432f,.706f,.59f},
                  {.173f,.417f,.652f,.594f},{.382f,.368f,.513f,.604f},
                  {.627f,.282f,.221f,.619f},{.729f,.115f,.094f,.641f}};
    if(type==Viper) {
        canopy[1].rz=.41f;canopy[2].rz=.636f;canopy[3].rz=.682f;canopy[4].rz=.695f;
        canopy[6].rz=.681f;
    }
    for(auto& c:canopy) {c.rx*=size;c.y*=size;}
    int arcs=type==Viper?4:nearView?16:full?8:4;
    auto window=[&](int i,int j) {
        float a=((float)j/arcs-.5f)*3.29f;
        return ring(canopy[i],canopy[std::max(i-1,0)],canopy[std::min(i+1,9)],a,offset);
    };
    Mat trim=type==Kestrel?navy:twin?storm:olive;
    for(int i=1;i<10;i++) {
        for(int j=0;j<arcs;j++) {
            Surface a=window(i-1,j),b=window(i-1,j+1),c=window(i,j+1),d=window(i,j);
            if(type==Viper) m.quad(a.p,b.p,c.p,d.p,full?glass:storm);
            else patch(m,a,b,c,d,full?glass:storm);
            if(!full) continue;
            bool bow=i==6 || i==9 || i==1 || ((twin || type==Viper) && i==3);
            if(bow) {
                m.tube(d.p,c.p,i==6?.025f:.017f,trim,5);
                if(nearView && i==6) m.tube(d.raised(.024f).p,c.raised(.024f).p,.008f,bright,4);
            }
            if(j==0 || (j==arcs/2 && (i>6 || type!=Kestrel)) || (type==Viper && j%2)) m.tube(a.p,d.p,.021f,trim,5);
            if(j==arcs-1) m.tube(b.p,c.p,.021f,trim,5);
        }
    }
    if(!full) return;
    m.box(offset+V{0,-.478f,.677f},{.548f,1.35f,.078f},black);
    m.box(offset+V{0,-.817f,.863f},{.45f,.104f,.425f},exhaust);
    m.ball(offset+V{0,-.513f,.831f},{.262f,.21f,.206f},tint(olive,.54f),10);
    m.ball(offset+V{0,-.466f,1.078f},{.15f,.157f,.163f},Mat(0x624638),12);
    m.ball(offset+V{0,-.455f,1.131f},{.168f,.171f,.116f},type==Kestrel?Mat(0xc8a260):deep,12);
    if(!nearView) return;
    m.tube(offset+V{0,-.063f,.711f},offset+V{0,-.112f,.932f},.025f,black);
    m.box(offset+V{0,.198f,.803f},{.598f,.125f,.291f},deep);
    m.box(offset+V{0,.16f,.99f},{.105f,.068f,.103f},gunmetal);
    for(int i=-2;i<=2;i++) {
        Surface dial={offset+V{.103f*i,.134f,.878f},-Y};
        disc(m,dial,.044f,satin,10);
        disc(m,dial.raised(.003f),.036f,black,10);
        ribbon(m,dial.raised(.006f),{dial.p+V{.021f,-.006f,.013f},-Y},.005f,white);
    }
    for(float s:{-1.f,1.f}) {
        m.tube(offset+V{s*.109f,-.692f,.966f},offset+V{s*.109f,-.367f,.976f},.027f,Mat(0xb2a880),6);
        m.tube(offset+V{s*.18f,-.52f,.853f},offset+V{s*.116f,-.15f,.841f},.055f,olive,7);
        m.ball(offset+V{s*.151f,-.455f,1.084f},{.038f,.077f,.074f},deep,8);
        m.ball(offset+V{s*.065f,-.319f,1.083f},{.068f,.036f,.041f},black,8);
    }
}

void Airframe::rails(int side) {
    if(type!=Kestrel || !full) return;
    Mesh& wing=parts[side?Right:Left];
    Foil w(type,false,side?1.f:-1.f);
    for(int i=side;i<8;i+=2) {
        V p=rocketMount(i);
        float t=fabsf(p.x)/w.span;
        wing.box(p+Z*.118f,{.082f,1.151f,.081f},gunmetal);
        for(float u:{.24f,.609f}) {
            V a=w.point(t,u,-1);
            wing.tube(a+Z*.023f,{p.x,a.y,-.44f},.035f,satin,5);
        }
        Mesh& m=rockets[i];
        m.tube(p-Y*.821f,p+Y*.497f,.081f,olive,nearView?12:6);
        m.tube(p+Y*.49f,p+Y*.659f,.093f,satin);
        m.tube(p+Y*.501f,p+Y*.549f,.094f,yellow);
        m.ball(p+Y*.654f,{.093f,.211f,.093f},Mat(0x3e4638),8);
        m.tube(p-Y*.822f,p-Y*.847f,.064f,black,7);
        for(int j=0;j<4;j++) {
            V d=axis(Y,j*PI*.5f+PI*.25f)*X;
            m.quad(p-Y*.806f+d*.074f,p-Y*.832f+d*.184f,
                   p-Y*.682f+d*.184f,p-Y*.546f+d*.074f,gray);
        }
    }
}

Airframe::Airframe(Type t,int quality):type(t),lod(quality),nearView(lod==0),full(lod<2),twin(type==Manta) {
    tubeBody();
    for(int i=0;i<2;i++) {
        foil(false,i);foil(true,i);rails(i);
        if(twin || i==0) {
            engine(i);
            fin(i,twin?(i?2.82f:-2.82f):0);
        }
    }
    cockpit();
}


// At operating speed a translucent swept annulus replaces the blades. The
// ring is invariant under rotation so aliasing cannot reverse the prop.
void propeller(Mesh& dst,const Plane& p,int engine,int lod,bool cockpit) {
    V hub=p.localEngine(engine);
    hub.y=propY(p.type)+.016f;
    float radius=p.type==Manta?1.884f:1.602f;
    float blur=sat((p.rpm[engine]-220.f)/780.f);
    if(blur<1) {
        for(int i=0;i<3;i++) {
            float angle=p.prop[engine]+2*PI*i/3;
            V d={sinf(angle),0,cosf(angle)},t=cross(Y,d);
            V previous[4]{};
            for(int j=0;j<=10;j++) {
                float u=.10f+.09f*j;
                float width=.054f+.063f*sinf(u*PI);
                V center=hub+d*radius*u-t*.061f*u*u;
                float pitch=.748f-.621f*u;
                V blade=(t*cosf(pitch)+Y*sinf(pitch))*width;
                V thickness=(t*sinf(pitch)-Y*cosf(pitch))*(.019f-.011f*u);
                V section[]={center-blade,center+thickness,center+blade,center-thickness};
                Mat paint=j>=10?yellow:j==9?red:j==2?bright:gunmetal;
                paint.alpha=(1-blur)*(1-blur*.53f);
                if(cockpit) paint.alpha*=.53f;
                if(j) for(int k=0;k<4;k++) {
                    int q=(k+1)%4;
                    dst.quad(previous[k],previous[q],section[q],section[k],paint);
                }
                for(int k=0;k<4;k++) previous[k]=section[k];
            }
        }
    }
    if(blur<.01f || lod>=2) return;
    int steps=lod==0?72:22;
    constexpr float ringRadius[]={.18f,.46f,.903f,.941f,.991f,1};
    for(int i=0;i<steps;i++) {
        float a=2*PI*i/steps,b=2*PI*(i+1)/steps;
        V d=V{sinf(a),0,cosf(a)}*radius,e=V{sinf(b),0,cosf(b)}*radius;
        for(int j=1;j<=5;j++) {
            float u=ringRadius[j-1],v=ringRadius[j];
            Mat paint=j==5?bright:j==4?yellow:j==3?red:gunmetal;
            float power=j==5?.31f:j==4?.196f:j==3?.093f:j==2?.126f:.17f;
            paint.alpha=power*blur*(cockpit?.57f:1);
            dst.quad(hub+d*u,hub+d*v,hub+e*v,hub+e*u,paint);
        }
    }
}

void tire(Mesh& dst,V center,Q pose,float radius,float spin,bool detail) {
    V axle=pose*X;
    int n=detail?22:9;
    int rings=detail?8:4;
    auto point=[&](int i,int j) {
        float angle=2*PI*i/n,roll=2*PI*j/rings;
        V d=pose*V{0,cosf(angle),sinf(angle)};
        V normal=d*cosf(roll)+axle*sinf(roll);
        return Surface{center+(d*.759f+normal*.241f)*radius,normal};
    };
    for(int i=0;i<n;i++) for(int j=0;j<rings;j++) {
        patch(dst,point(i,j),point(i+1,j),point(i+1,j+1),point(i,j+1),rubber);
    }
    dst.tube(center-axle*.183f*radius,center+axle*.183f*radius,radius*.543f,satin,n);
    for(float side:{-1.f,1.f}) {
        Surface discFace{center+axle*(.187f*radius*side),axle*side};
        disc(dst,discFace,radius*.426f,gunmetal,n);
        disc(dst,discFace.raised(.005f),radius*.186f,bright,n);
        if(detail) for(int i=0;i<6;i++) {
            V d=pose*V{0,cosf(spin+PI*i/3),sinf(spin+PI*i/3)};
            disc(dst,{discFace.p+d*(radius*.323f)+discFace.n*.003f,discFace.n},radius*.055f,satin,5);
            if(i==0)
                ribbon(dst,{center+discFace.n*(radius*.25f)+d*(radius*.67f),discFace.n},
                           {center+discFace.n*(radius*.25f)+d*(radius*.84f),discFace.n},.018f,white);
        }
    }
}

void mainGear(Mesh& dst,const Plane& p,int side,int lod) {
    float s=side?1.f:-1.f;
    float progress=sat((p.gear-.14f)/.77f);
    Q fold=axis(Y,(1-progress)*s*1.319f);
    V knuckle={s*2.159f,.411f,-.265f};
    V wheel=knuckle+fold*V{-s*.309f,.149f,-1.315f+p.compression[side]};
    V normal=fold*X*s;
    // Doors lead the wheel on extension and follow it on retraction.
    Foil w(p.type,false,s);
    V a=w.point(2.23f/w.span,.103f,-1)-Z*.016f;
    V b=w.point(2.23f/w.span,.394f,-1)-Z*.016f;
    V c=w.point(.736f/w.span,.412f,-1)-Z*.016f;
    V d=w.point(.736f/w.span,.137f,-1)-Z*.016f;
    if(lod==0) {
        if(p.gear>.015f) {
            dst.quad(a,b,c,d,black);
            dst.tube(a,b,.024f,satin);
        }
        Q door=axis(Y,-s*sat(p.gear/.18f)*1.44f);
        V e=a+door*((d-a)*.566f);
        V f=b+door*((c-b)*.566f);
        dst.quad(a,b,f,e,satin);
        dst.tube(e,f,.012f,deep,5);
        Q inner=axis(Y,s*sat(p.gear/.18f)*sat((1-p.gear)/.14f)*1.55f);
        dst.quad(c,d,d+inner*((a-d)*.428f),c+inner*((b-c)*.428f),p.type==Kestrel?silver:gray);
    }
    if(p.gear<.08f) return;
    V bearing=wheel+normal*.109f;
    V upper=mix(knuckle,bearing,.62f);
    dst.tube(knuckle,upper,.086f,satin,8);
    dst.tube(upper,bearing,.054f,bright,8);
    dst.tube(wheel-normal*.094f,bearing,.058f,gunmetal,8);
    if(lod==0) {
        V elbow=mix(upper,bearing,.47f)-Y*.117f;
        dst.tube(upper,elbow,.025f,gunmetal,6);
        dst.tube(elbow,bearing,.026f,gunmetal,6);
        dst.tube(knuckle-Y*.351f,mix(knuckle,upper,.742f),.044f,satin,8);
        dst.tube(knuckle-X*s*.432f,mix(knuckle,upper,.58f),.039f,gunmetal,6);
        dst.tube(upper-Y*.07f,bearing-Y*.06f,.012f,black,4);
        dst.tube(upper,mix(upper,bearing,.143f),.071f,gunmetal,8);
    }
    tire(dst,wheel,fold,.34f,-p.wheel,lod==0);
}

void tailGear(Mesh& dst,const Plane& p,int lod) {
    if(p.gear<.18f) return;
    V joint={0,-3.639f,-.171f};
    Q fold=axis(X,-sat((1-p.gear)/.82f)*1.672f);
    Q steering=axis(Z,-p.yaw*.45f);
    V hub=joint+fold*V{0,-.111f,-.589f+p.compression[2]};
    V pivot=mix(joint,hub,.58f)+Y*.064f;
    dst.tube(joint,pivot,.047f,bright);
    for(float s:{-1.f,1.f})
        dst.tube(pivot,hub+steering*X*s*.054f,.022f,gunmetal,6);
    tire(dst,hub,steering,.15f,-p.wheel*(.34f/.15f),lod==0);
}


// Project simulation hits back onto the rendered skins. Collision volumes
// and curved skins can differ by several centimetres. Keep a small cache of
// the resulting local contact points, indexed by hit, for detached parts too.
Surface contactPoint(const Airframe& frame,Mark hit) {
    struct Cached { const Airframe* owner=nullptr; Mark hit{}; Surface result{}; };
    static Cached cache[384];
    static size_t cursor=0;
    for(const Cached& c:cache) {
        if(c.owner==&frame && c.hit.part==hit.part && len2(c.hit.p-hit.p)<.000001f) return c.result;
    }
    const auto& vertices=frame.parts[hit.part].v;
    float best=1e9f;
    Surface result={hit.p,unit(hit.n,Z)};
    auto closest=[&](V a,V b) {
        V v=b-a;
        return a+v*sat(dot(hit.p-a,v)/std::max(.0000001f,len2(v)));
    };
    for(size_t i=0;i<vertices.size();i+=3) {
        V a=vertices[i].p,b=vertices[i+1].p,c=vertices[i+2].p;
        V n=unit(cross(b-a,c-a));
        if(len2(n)<.9f) continue;
        V projection=hit.p-n*dot(hit.p-a,n);
        if(dot(cross(b-a,projection-a),n)<0 || dot(cross(c-b,projection-b),n)<0 || dot(cross(a-c,projection-c),n)<0) {
            projection=closest(a,b);
            for(V candidate:{closest(b,c),closest(c,a)})
                if(len2(hit.p-candidate)<len2(hit.p-projection)) projection=candidate;
        }
        float score=len2(hit.p-projection)+.003f*(1.f-dot(n,hit.n));
        if(score<best) {
            best=score;
            result={projection,n};
        }
    }
    cache[cursor++%384]={&frame,hit,result};
    return result;
}

void scar(Mesh& dst,const Airframe& frame,Mark hit,int id) {
    Surface s=contactPoint(frame,hit).raised(.012f);
    disc(dst,s,.105f,Mat(0x282522,.72f,.06f,.36f),11);
    disc(dst,s.raised(.002f),.055f,soot,11);
    disc(dst,s.raised(.004f),.038f,black,8);
    V u=unit(cross(s.n,fabsf(s.n.z)>.91f?Y:Z)),v=cross(s.n,u);
    V center=s.p+s.n*.006f;
    for(int i=0;i<7;i++) {
        float a=i*.882f+id*1.17f;
        V d=u*sinf(a)+v*cosf(a),t=cross(s.n,d);
        dst.tri(center+d*.032f-t*.009f,center+d*(.056f+.023f*sinf(i*8.717f))+s.n*.009f,
                center+d*.032f+t*.009f,i%2?bright:seam);
    }
}

void fracture(Mesh& dst,const Foil& w,bool loose) {
    float station=w.root();
    V out=X*w.sign*(loose?-1.f:1.f);
    auto point=[&](float u,float face) {
        return w.point(station,u,face)+(loose?V{}:out*.061f);
    };
    for(int i=0;i<22;i++) {
        float u=float(i)/22,v=float(i+1)/22;
        V a=point(u,1),b=point(v,1),c=point(v,-1),d=point(u,-1);
        dst.quad(a,b,c,d,black);
        float length=.161f+.13f*sinf(i*7.42f);
        dst.tri(a,b,mix(a,b,.327f)+out*length+Z*(.119f*sinf(i*3.48f)),i%2?satin:soot);
        dst.tri(c,d,mix(d,c,.697f)+out*(length*.7f)-Z*(.085f*cosf(i*1.47f)),i%2?silver:deep);
        if(i%4==1) dst.tube(a+out*.056f,d+out*.09f,.018f,satin,5);
    }
    for(float u:{.24f,.573f}) {
        V center=point(u,0);
        dst.box(center+out*.132f,{.59f,.078f,.12f},gunmetal);
        dst.box(center+out*.14f+Z*.069f,{.64f,.114f,.021f},exhaust);
        dst.tube(center- Y*.121f,center-Y*.059f+out*.41f-Z*.184f,.013f,black,5);
    }
}

} // namespace

void aircraft(Mesh& mesh,const Plane& p,int lod,int part,bool cockpit) {
    static std::unique_ptr<Airframe> cache[3][3];
    lod=clamp(lod,0,2);
    auto& frame=cache[p.type][lod];
    if(!frame) frame=std::make_unique<Airframe>(p.type,lod);
    const Airframe& f=*frame;
    auto attached=[&](int section) {
        if(part>=0) return part==section;
        return !(p.detached&(1u<<section));
    };
    for(int j=0;j<Parts;j++) {
        if(attached(j) && (!cockpit || j==Engine || j==Left || j==Right)) append(mesh,f.parts[j]);
    }
    for(int side=0;side<2;side++) {
        float s=side?1.f:-1.f;
        Component wing=side?Right:Left;
        bool present=attached(wing);
        if(present) {
            f.aileron[side].appendTo(mesh,-s*rad(21)*p.roll);
            f.flap[side].appendTo(mesh,rad(38)*p.flap);
            if(lod<2 && p.type==Kestrel) {
                for(int rail=side;rail<8;rail+=2)
                    if(rail>=8-p.rockets) append(mesh,f.rockets[rail]);
            }
            if(lod<2 && !cockpit) mainGear(mesh,p,side,lod);
        }
        if(lod<2 && (part==wing || (attached(Body) && !present)))
            fracture(mesh,Foil(p.type,false,s),part==wing);
        if(attached(Tail) && !cockpit) {
            f.elevator[side].appendTo(mesh,-rad(23)*p.pitch);
            f.rudder[side].appendTo(mesh,rad(26)*p.yaw);
        }
        if((!side || p.type==Manta) && attached(side?Engine2:Engine))
            propeller(mesh,p,side,lod,cockpit);
    }
    if(attached(Tail) && !cockpit && lod<2) tailGear(mesh,p,lod);
    if(lod<2 && attached(Body) && !attached(Tail))
        disc(mesh,{{0,p.type==Manta?-5.f:-3.34f,.086f},-Y},p.type==Manta?.463f:.322f,black,16);
    if(lod<2 && attached(Body) && !attached(Engine) && p.type!=Manta)
        disc(mesh,{{0,1.281f,0},Y},.612f,soot,16);
    if(lod==0) for(int i=0;i<p.markCount;i++)
        if(attached(p.marks[i].part)) scar(mesh,f,p.marks[i],i);
}
