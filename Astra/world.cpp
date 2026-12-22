#include "world.h"

std::vector<Cell> cells;
std::vector<Instances> instances;

namespace {
constexpr unsigned seed=19440817;

// Integer avalanche with a full period additive step. Terrain sampling does
// not consume the placement generator, so flight paths cannot affect scenery.
unsigned scatter(unsigned n){
    n^=n>>16;
    n*=0x2c1b3c6d;
    n^=n>>13;
    n*=0x297a2d39;
    return n^(n>>15);
}
float fraction(unsigned n){return float(n>>8)*(1.f/16777216);}
struct Generator {
    unsigned n=seed;
    float operator()(float a=0,float b=1){return mix(a,b,fraction(scatter(n+=0x9e3779b9)));}
};
float smooth(float t){t=sat(t);return t*t*(3-2*t);}
float ramp(float a,float b,float x){return smooth((x-a)/(b-a));}
float sq(float a){return a*a;}
float field(float x,float y,float scale){
    x/=scale;
    y/=scale;
    int u=int(floorf(x)), v=int(floorf(y));
    auto corner=[](int i,int j){return fraction(scatter(unsigned(i)*0xd8163841u+unsigned(j)*0xcb1ab31fu+seed));};
    float s=smooth(x-float(u));
    return mix(mix(corner(u,v),corner(u+1,v),s),mix(corner(u,v+1),corner(u+1,v+1),s),smooth(y-float(v)));
}
float fold(float x,float y,float scale){
    return (field(x,y,scale)-.5f)*1.3f+(field(x-y,x+y,scale*.56f)-.5f)*.5f+(field(x,y,scale*.153f)-.5f)*.2f;
}
float oval(float x,float y,float w,float h){return 1-sqrtf(sq(x/w)+sq(y/h));}
float hill(float x,float y,float w,float h){return sq(sat(1-sq(x/w)-sq(y/h)));}

// Crags around the outer bays. All silhouettes are physical landforms.
struct Outcrop{float x,y,w,h,top;};
constexpr Outcrop islands[]={
    {-6300,-2050,2260,1450,440},{-5600,6340,900,520,122},
    {5300,4500,840,1200,154},{6500,-1100,1100,1800,275},
    {-4300,12450,2900,1880,655},{3000,11900,2200,1400,415},
    {8550,9000,1650,1840,485},{-10750,4750,1570,3530,643},
    {-1000,-7100,2680,1150,335},{10900,270,1200,1800,346},
    {-20000,11200,6550,11200,1623},{18400,5400,4850,12700,1350},
    {5500,23100,11200,5450,1760},{-6800,21100,8600,4590,1325},
    {-16300,-5500,2750,8550,1150},{-11700,-13300,5300,4620,1140},
    {5700,-15500,14000,4400,1440}
};

float distantTerrain(float x,float y){
    float best=-90;
    for(auto island:islands){
        float u=(x-island.x)/island.w,v=(y-island.y)/island.h;
        if(fabsf(u)>1.4f || fabsf(v)>1.4f) continue;
        float n=fold(x,y,island.w*.39f);
        float b=1-sqrtf(u*u+v*v)+n*.36f;
        float talus=1-fabsf(fold(x-y*.28f,y,island.w*.265f));
        float altitude=b*island.top*(talus*.88f+.44f);
        best=std::max(best,altitude);
    }
    return best;
}
float home(float x,float y){
    float level=std::max(std::max(-285-x,x-64),fabsf(y)-864);
    if(level<0) return 18-1.6f*ramp(864,780,fabsf(y))*ramp(6,1,fabsf(x-49));
    float distance=sqrtf(x*x+sq(y-1150));
    float n=fold(x,y,294)*ramp(0,350,distance);
    float bay=oval(x,y+650,1510,1800)+n*.19f;
    float slope=ramp(.36f,-.05f,bay);
    float height=18-120*std::max(0.f,.15f-bay);
    height+=slope*bay*14;
    float rolling=84*hill(x+885,y+640,712,1470)+19*hill(x-738,y+282,745,1350);
    height+=(rolling+13*n+3*fold(x,y,76))*ramp(.01f,.23f,bay);
    float head=std::max(oval(x-1130,y-1120,473,606),oval(x-1050,y-470,430,700));
    head+=fold(x,y,202)*.155f;
    float bluff=std::min(head*346,43+18*n+5*fold(x,y,50))+9*hill(x-1400,y-1310,250,315);
    bluff=mix(62.f,bluff,ramp(57,111,sqrtf(sq(x-1150)+sq(y-1450))));
    height=std::max(height,bluff);
    // The port occupies a flat shelf on the sheltered, east-facing bay.
    float port=std::max(oval(x+1960,y-2550,511,1060),oval(x+2020,y-1460,367,696));
    float shelf=std::max(fabsf(y-2580)-225,fabsf(x+1690)-145);
    float west=std::min(5+(port+fold(x,y,309)*.22f)*121,shelf*.08f+6+(1-field(x,y,185))*16);
    float dock=std::max(fabsf(y-2580)-218,fabsf(x+1690)-116);
    west=mix(4.f,west,ramp(0,112,dock));
    west=std::min(west,(-1554-x+sat((fabsf(y-2580)-205)*.02f)*115)*.30f);
    height=std::max(height,west);
    return mix(18.f,height,ramp(0,149,level));
}
float north(float x,float y){
    float n=fold(x,y,444);
    float shore=oval(x-350,y-6300,2060,1460)+n*.235f+.055f*fold(x,y,117);
    float undulating=22+31*field(x,y,540)+14*n+4*fold(x,y,112);
    float ridge=hill(x-1390-(y-6370)*.20f,y-6370,1120,1970);
    float peak=sqrtf(sq(x-1390)+sq(y-6370));
    float crag=420-111*fabsf(fold(x,y,426))*ramp(0,270,peak);
    float high=mix(undulating,crag,ridge);
    high+=110*hill(x+410,y-7260,1150,612);
    float cliff=mix(278.f,955.f,ramp(250,1580,x));
    return std::min(high,shore*cliff);
}

struct Solid{V low,high;};
std::vector<Solid> solids;
void block(V center,V size){solids.push_back({center-size*.5f,center+size*.5f});}
}

float terrain(float x,float y){
    if(x>-3000 && x<2200 && y>-3000 && y<4200) return std::max(-90.f,home(x,y));
    if(x>-2600 && x<3300 && y>=4200 && y<8500) return std::max(-90.f,north(x,y));
    return distantTerrain(x,y);
}

bool obstacle(V a,V b,float radius,float& t){
    // Swept volume against the same building bounds used by scenery generation.
    if(std::min(a.z,b.z)>220+radius || std::min(a.x,b.x)>1350+radius ||
       std::max(a.x,b.x)<-1900-radius || std::max(a.y,b.y)<-900-radius ||
       std::min(a.y,b.y)>7400+radius) return false;
    V d=b-a;
    float best=2;
    for(const Solid& s:solids){
        float lo=0,hi=std::min(1.f,best);
        auto slab=[&](float p,float direction,float lower,float upper){
            lower-=radius;
            upper+=radius;
            if(fabsf(direction)<1.e-7f) return p>=lower && p<=upper;
            float l=(lower-p)/direction,h=(upper-p)/direction;
            lo=std::max(lo,std::min(l,h));hi=std::min(hi,std::max(l,h));
            return lo<=hi;
        };
        if(slab(a.x,d.x,s.low.x,s.high.x) && slab(a.y,d.y,s.low.y,s.high.y) && slab(a.z,d.z,s.low.z,s.high.z))
            best=lo;
    }
    if(best>1) return false;
    t=best;
    return true;
}

namespace {
constexpr float tiling=384, resolution=12;
constexpr float turfFX=4,rockFX=5,tarmacFX=6,leafFX=7,wallFX=8;
const Mat amber{0xffb74d,.53f,0,1,3}, milk{0xe7e6d4,.78f}, black{0x28272a,.85f}, iron{0x474b4b,.60f,.3f},
          windows{0x3e6370,.18f,.25f}, rusty{0x98482e,.64f,.35f}, signal{0xd43621,.55f}, yellow{0xf6be47,.57f};
V slope(float x,float y,float r){
    return unit({terrain(x-r,y)-terrain(x+r,y),terrain(x,y-r)-terrain(x,y+r),2*r});
}
V ground(float x,float y,float lift=0){return {x,y,terrain(x,y)+lift};}
// Sample the same diagonal used to triangulate the local terrain. Used by roads,
// wall ends and the bases of trees to seat them even on steep slopes.
V surface(float x,float y,float lift=0){
    float u=floorf(x/resolution)*resolution,v=floorf(y/resolution)*resolution;
    float a=(x-u)/resolution,b=(y-v)/resolution,m=std::min(a,b);
    float h=terrain(u,v)*(1-std::max(a,b))+terrain(u+resolution,v+resolution)*m+
          (a>b?terrain(u+resolution,v):terrain(u,v+resolution))*fabsf(a-b);
    return {x,y,h+lift};
}
V rotate2(float angle){return {cosf(angle),sinf(angle),0};}
V tint(unsigned rgb){return Mat(rgb).color;}
V pigment(unsigned a,unsigned b,float t){return mix(tint(a),tint(b),sat(t));}

Mat landCover(V p,V normal,float detail){
    float x=p.x,y=p.y,h=p.z;
    float broad=field(x,y,162),small=field(x,y,38);
    float vegetation=(broad*.6f+small*.25f+field(x-y,x+y,95)*.15f);
    V scrub=pigment(0x536741,0x998e4a,vegetation);
    V turf=pigment(0x52673d,0xb6ac65,vegetation);
    V grass=mix(turf,scrub,ramp(220,780,h));
    if(detail>0){
        float woods=field(x+138,y,258)*.6f+field(y,x,107)*.4f;
        if(fabsf(x)>320 || fabsf(y)>1032)
            grass=mix(grass,pigment(0x4a6138,0x758047,small),.76f*ramp(.45f,.68f,woods));
        if(y<910 && fabsf(y)<950 && fabsf(x)<330){
            float wet=ramp(11,2,fabsf(x-49));
            grass=mix(pigment(0x717e49,0xbbb066,vegetation),tint(0x535e3b),wet);
        }
        // Wind-cut field boundaries divide the cultivable ground along the valley.
        if(y>4800 && h<108 && x<563){
            float v=y-6180+x*.14f,u=x-v*.195f;
            float a=field(floorf(u/153),floorf(v/104),1);
            V crop=a<.58f?pigment(0x708343,0x9ca551,a*1.72f):pigment(0xb59056,0xccb266,(a-.58f)*2.4f);
            float farm=ramp(750,470,fabsf(v))*ramp(940,695,fabsf(u+330))*ramp(18,30,h);
            grass=mix(grass,crop*(.85f+.25f*small),farm);
        }
    }
    V rock=pigment(0x515354,0x918a7a,.64f*broad+.36f*small);
    float scree=std::max(ramp(.97f,.71f,normal.z),ramp(245,425,h)*(.65f+.35f*small));
    V color=mix(grass,rock,scree);
    float sand=(1-ramp(1,6+broad*4,h))*ramp(.79f,.99f,normal.z);
    color=mix(color,pigment(0xa48663,0xe5cc98,sat(h*.22f)),sand);
    Mat m(0xffffff,.93f,0,1,scree>.55f?rockFX:turfFX);
    m.color=color*(.89f+.20f*field(x,y,13));
    return m;
}
void canopy(Mesh& mesh,V p,float h,float r,unsigned hue,float shape,bool fir,bool low){
    // Both resolutions share the same crown outline and placement seed.
    Mat main(hue,.91f,0,1,leafFX);
    bool nearStrip=!low && fabsf(p.y)<1200 && fabsf(p.x)<800;
    auto point=[&](float a,float t,float radius){
        float noise=.97f+.15f*sinf(3*a+shape+3*t)+.09f*cosf(5*a-shape);
        return p+rotate2(a)*(r*radius*noise)+V{.11f*r*shape*t,0,h*(t+.042f*radius*sinf(3*a+shape+t))};
    };
    int count=low?5:nearStrip?11:6;
    auto crown=[&](V a,V b,V c,V center,Mat base){
        V face=unit(cross(b-a,c-a),Z);
        auto corner=[&](V u){
            V n=unit(u-center,face);
            Mat shade=base;
            shade.color*=.78f+.37f*n.z;
            mesh.vert(u,unit(n+face*.28f),shade);
        };
        corner(a);corner(b);corner(c);
    };
    auto layer=[&](float z,float w,float mid,float wide,float top){
        V center=point(0,mid+.014f,0);
        for(int i=0;i<count;++i){
            float a=shape+i*2*PI/count,b=a+2*PI/count;
            V l=point(a,z,w),k=point(b,z,w),j=point(a,mid,wide),o=point(b,mid,wide);
            Mat side=main;
            side.color*=1.04f+.107f*cosf(7*a+shape);
            if(low){
                crown(j,o,point(0,top,0),center,side);
                crown(o,j,p-Z*.62f,center,side);
            }else{
                crown(l,k,o,center,side);
                crown(l,o,j,center,side);
                if(fir){
                    crown(j,o,point(0,top,0),center,side);
                    if(nearStrip){
                        V wing=point(a+PI/count,mid-.08f,wide*1.16f);
                        crown(j,wing,o,center,side);
                    }
                }else {
                    V u=point(a,.79f,.69f),v=point(b,.79f,.69f);
                    crown(j,o,u,center,side);
                    crown(o,v,u,center,side);
                    crown(u,v,point(0,top,0),center,side);
                }
                crown(k,l,point(0,z*.67f,0),center,side);
            }
        }
    };
    if(fir){
        if(!low)layer(.19f,.44f,.26f,1,.68f);
        layer(.37f,.52f,low?.31f:.43f,low?1.f:.82f,low?1:.86f);
        if(!low)layer(.51f,.35f,.59f,.61f,1);
    }else {
        layer(.26f,.57f,.52f,.94f,nearStrip?.95f:1);
        // Plumes of leaves sit at different heights around each outer branch.
        // These silhouettes are only needed alongside the departure corridor.
        if(nearStrip){
            for(int j=0;j<7;j++){
                float a=j*2.39f+shape;
                float elevation=.50f+.28f*(j/7.f)+.05f*cosf(a*5);
                V core=point(a,elevation,.76f-j*.079f);
                float width=r*(.48f+.109f*sinf(a*3+shape));
                for(int k=0;k<5;k++){
                    V u=rotate2(a+k*2*PI/5),v=rotate2(a+(k+1)*2*PI/5);
                    V l=core+u*width,o=core+v*width;
                    V upper=core+Z*(width*.69f);
                    V lu=upper+u*(width*.74f),ou=upper+v*(width*.74f);
                    V tip=core+V{width*.11f,0,width*1.06f};
                    V foot=core-Z*(width*.85f);
                    Mat leaves=main;
                    leaves.color*=1.04f+.23f*sinf(a+k*.2f);
                    crown(l,o,ou,core,leaves);
                    crown(ou,lu,l,core,leaves);
                    crown(lu,ou,tip,core,leaves);
                    crown(foot,o,l,core,leaves);
                }
            }
        }
    }
    if(!low){
        V root=p-Z*1.1f,top=p+Z*(h*.54f);
        for(int i=0;i<4;i++){
            V a=rotate2(PI*i*.5f),b=rotate2(PI*(i+1)*.5f);
            mesh.quad(root+a*.26f,root+b*.26f,top+b*.14f,top+a*.14f,Mat(0x594334));
        }
    }
}
float headRoad(float y){return 1112+.033f*(y-1200)+87*sinf(y*.008f);}
void forest(Cell& cell,float x0,float y0){
    Generator random{scatter(unsigned(int(x0))*7723u+unsigned(int(y0))*1597u+seed)};
    for(int i=0;i<261;i++){
        float x=x0+random(0,tiling),y=y0+random(0,tiling);
        if(y>-985 && y<1032 && x>-275 && x<99) continue;
        if(fabsf(y-2580)<335 && x<-1110) continue;
        if(y>205 && y<1640 && fabsf(x-headRoad(y))<25) continue;
        if(fabsf(y-1450)<91 && fabsf(x-1150)<137) continue;
        if(y>4970 && y<7280 && fabsf(x+410)<980 && fabsf(y-6180+x*.14f)<805) continue;
        if(fabsf(x-(y+699)*.537f)<73 && y<1450) continue;
        float density=field(x+138,y,258)*.6f+field(y,x,107)*.4f;
        bool row=(y>-847 && y<808 && x>99 && x<137);
        if(!row && density<.575f) continue;
        V p=surface(x,y);
        if(p.z<7 || p.z>277 || slope(x,y,9).z<.89f) continue;
        float shape=random(-2,2);
        bool pine=random()<.31f+p.z*.0015f;
        float h=random(8,19)*(row?.78f:1),r=h*(pine?.29f:random(.31f,.52f));
        unsigned fir[]={0x2d4938,0x44583b,0x385540,0x3d4d36};
        unsigned leaf[]={0x626e39,0x6a7842,0x4c6038,0x455b36};
        unsigned color=(pine?fir:leaf)[int(random(0,4))];
        canopy(cell.high,p,h,r,color,shape,pine,false);
        canopy(cell.low,p,h,r,color,shape,pine,true);
        if(density>.66f && !row && fabsf(x)>305){
            for(int j=0;j<3;j++){
                V b=p+rotate2(shape+2.18f*j)*(r*1.7f);
                V foot=surface(b.x,b.y);
                if(foot.z<6 || fabsf(foot.z-p.z)>3.7f)continue;
                canopy(cell.high,foot,h*.72f,r*.84f,leaf[j],-shape,true,true);
                canopy(cell.low,foot,h*.72f,r*.84f,leaf[j],-shape,true,true);
            }
        }
    }
}
void landTile(float x0,float y0,int count,float step,bool local){
    // Each low-detail tile keeps all four fine outer edges. This prevents
    // cracks between levels without floating skirts at sea level.
    auto sample=[&](float x,float y){return local?terrain(x,y):distantTerrain(x,y);};
    float ceiling=-100;
    float heights[35][35]{};
    for(int j=-1;j<=count+1;++j) for(int i=-1;i<=count+1;++i){
        float h=sample(x0+step*i,y0+step*j);
        heights[j+1][i+1]=h;
        ceiling=std::max(ceiling,h);
    }
    if(ceiling<0)return;
    Cell& cell=cells.emplace_back();
    auto& fine=cell.high.v;
    auto& low=cell.low.v;
    Vertex points[33][33];
    for(int j=0;j<=count;j++)for(int i=0;i<=count;i++){
        V p{x0+step*i,y0+step*j,heights[j+1][i+1]};
        V n=unit({heights[j+1][i]-heights[j+1][i+2],heights[j][i+1]-heights[j+2][i+1],2*step});
        points[j][i]={p,n,landCover(p,n,local?1.f:0.f)};
    }
    fine.reserve(count*count*6);
    auto face=[](std::vector<Vertex>& out,const Vertex& a,const Vertex& b,const Vertex& c){
        if(a.p.z<-.4f && b.p.z<-.4f && c.p.z<-.4f) return;
        out.push_back(a);out.push_back(b);out.push_back(c);
    };
    for(int j=0;j<count;j++)for(int i=0;i<count;i++){
        auto a=points[j]+i,b=points[j+1]+i;
        face(fine,a[0],a[1],b[1]);face(fine,a[0],b[1],b[0]);
    }
    if(local) {
        float cx=x0+tiling*.5f,cy=y0+tiling*.5f;
        // Keep terrain and road decks on the same triangles across LOD changes.
        bool roadbed=(fabsf(cx+350)<1250&&fabsf(cy-6180)<1080) ||
                     (fabsf(cx-1130)<360&&fabsf(cy-900)<800) ||
                     (fabsf(cx+1650)<300&&fabsf(cy-2580)<444);
        if(roadbed) low=fine;
        else for(int j=0;j<count;j+=4)for(int i=0;i<count;i+=4){
            auto& m=points[j+2][i+2];
            for(int k=0;k<4;k++){
                if(j==0 || k==0) face(low,m,points[j][i+k],points[j][i+(j?4:k+1)]);
                if(i+4==count || k==0) face(low,m,points[j+k][i+4],points[j+(i+4==count?k+1:4)][i+4]);
                if(j+4==count || k==0) face(low,m,points[j+4][i+(j+4==count?k+1:4)],points[j+4][i+k]);
                if(i==0 || k==0) face(low,m,points[j+(i?4:k+1)][i],points[j+k][i]);
            }
        }
        forest(cell,x0,y0);
    }
}
void landscape(){
    for(int i=-7;i<8;i++)for(int j=-8;j<22;j++)
        landTile(i*tiling,j*tiling,32,resolution,true);
    // Outer islands share a single sample lattice, even outside the patrol radius.
    for(int i=-13;i<13;i++)for(int j=-10;j<13;j++)
        landTile(i*2560.f,j*2560.f,32,80.f,false);
}


void rectangle(Mesh& m,V p,float w,float h,Mat color){
    V dx=X*(w*.5f),dy=Y*(h*.5f);
    m.quad(p-dx-dy,p+dx-dy,p+dx+dy,p-dx+dy,color);
}
void stripe(Mesh& m,V a,V b,float width,Mat color){
    V side=unit(cross(b-a,Z))*width*.5f;
    m.quad(a-side,a+side,b+side,b-side,color);
}
const Mat paint(0xebe4ce,.83f,0,1,tarmacFX),asphalt(0x515459,.88f,0,1,tarmacFX),concrete(0x87827a,.91f,0,1,tarmacFX);
void runway(Mesh& m,bool low){
    Generator random;
    // Concrete shoulders, slab repairs and offset aggregate bands.
    rectangle(m,{0,0,18.007f},47,1600,concrete);
    for(int lane=-4;lane<4;lane++){
        float y=-800;
        while(y<800){
            float next=std::min(800.f,y+random(52,119));
            Mat slab=asphalt;
            slab.color*=random(.935f,1.05f);
            rectangle(m,{5.5f*(lane+.5f),(y+next)*.5f,18.015f},5.5f,next-y,slab);
            y=next;
        }
    }
    for(float side:{-1.f,1.f}){
        rectangle(m,{side*20.8f,0,18.024f},.55f,1596,paint);
        for(int i=0;i<6;i++) rectangle(m,{side*(2.5f+3.15f*i),-758,18.024f},1.63f,28,paint);
        for(int i=0;i<6;i++) rectangle(m,{side*(2.5f+3.15f*i),758,18.024f},1.63f,28,paint);
        rectangle(m,{side*12,-500,18.024f},5,43,paint);
        rectangle(m,{side*12,500,18.024f},5,43,paint);
        for(int i=0;i<3;i++)for(float end:{-1.f,1.f}){
            rectangle(m,{side*(9.f+i*2.35f),end*582,18.024f},1.3f,23,paint);
            if(i<2)rectangle(m,{side*(9.f+i*2.35f),end*394,18.024f},1.3f,23,paint);
        }
    }
    auto number=[&](int digit,float dx,float end){
        auto stroke=[&](float x,float y,float w,float h){
            rectangle(m,{(dx+x)*end,(y-643)*end,18.024f},w,h,paint);
        };
        if(digit==1){
            stroke(1,0,2.1f,26);
            stroke(-1,11,2,4);
        }else{
            for(int i=-1;i<=1;i++)stroke(0,i*11.7f,9,2.6f);
            for(float q:{-1.f,1.f}){
                if(digit!=3)stroke(-3.45f,q*5.85f,2.1f,9.1f);
                if(digit!=6 || q<0)stroke(3.45f,q*5.85f,2.1f,9.1f);
            }
        }
    };
    number(3,-6,1);number(6,6,1);
    number(1,-6,-1);number(8,6,-1);
    for(int i=-15;i<=15;i++) rectangle(m,{0,i*39.f,18.024f},.65f,20,paint);
    for(float q:{1.f,-1.f})rectangle(m,{0,q*695,18.024f},.65f,24,paint);
    if(low)return;
    for(int a=0;a<270;a++){
        float y=random(-797,790),x=random(-19,19);
        Mat patch=asphalt;
        patch.color*=random(.71f,.91f);
        rectangle(m,{x,y,18.017f+.00003f*(a%13)},random(.1f,1.5f),random(.5f,5.5f),patch);
        if(a%3==0){
            V point{x,y,18.020f};
            for(int j=0;j<7;j++){
                V next=point+V{random(-.8f,.8f),random(.18f,.89f),0};
                stripe(m,point,next,random(.021f,.064f),Mat(0x393a3b));point=next;
            }
        }
    }
    for(int a=0;a<130;a++){
        float end=(a%2)?1.f:-1.f;
        float offset=random(-4,4)+random(-2,2);
        float y=random(-798,-336),size=random(20,170),drift=random(-1.3f,1.3f);
        float width=random(.044f,.19f);
        Mat rubber(0x414347,.89f,0,1,tarmacFX);
        rubber.color*=random(.76f,1.08f);
        for(float side:{-1.f,1.f}){
            V last{};
            for(int i=0;i<=7;i++){
                float s=i/7.f;
                V point{offset+side*1.86f+drift*s*s,(y+s*size)*end,18.018f+.00004f*(a%22)};
                if(i){
                    Mat c=rubber;c.color=mix(c.color,asphalt.color,sq(s));
                    stripe(m,last,point,width,c);
                }
                last=point;
            }
        }
    }
}
void apron(Mesh& m,bool low){
    rectangle(m,{-132,-220,18.006f},138,835,concrete);
    for(float y:{-595.f,-275.f,110.f}){
        rectangle(m,{-53,y,18.009f},62,21,asphalt);
        for(float s:{-1.f,1.f}){
            m.tri({-22,y+s*10,18.009f},{-42,y+s*10,18.009f},{-22,y+s*30,18.009f},asphalt);
        }
        rectangle(m,{-54,y,18.028f},65,.25f,yellow);
        for(float end:{-1.f,1.f}){
            V last{-22,y,18.028f};
            for(int step=1;step<=20;step++){
                float a=PI*.5f*step/20;
                V next{-22+21*sinf(a),y+end*21*(1-cosf(a)),18.028f};
                stripe(m,last,next,.26f,yellow);last=next;
            }
        }
    }
    rectangle(m,{-82,-223,18.026f},.3f,750,yellow);
    for(float y:{-472.f,-302.f,-132.f}){
        rectangle(m,{-107,y,18.026f},50,.35f,yellow);
        rectangle(m,{-118,y,18.026f},2.1f,18,milk);
    }
    if(!low){
        Mat gap(0x635f59,.89f);
        for(float y=-635;y<197;y+=9)rectangle(m,{-132,y,18.009f},138,.041f,gap);
        for(float x=-198;x<-65;x+=9)rectangle(m,{x,-220,18.009f},.041f,835,gap);
    }
}
void hangar(Mesh& m,V p,bool low,int number){
    // Steel arch ribs and alternating strips of weathered zinc.
    Mat siding(0x737e74,.70f,.20f,1,wallFX),shade(0x333d3e),frame(0x545e5d,.63f,.19f);
    m.box(p+Z*4.4f,{59,78,9},siding);
    auto arch=[&](float t){return V{0,39.5f*cosf(t),8.9f+10.2f*sinf(t)};};
    const int steps=low?9:35;
    for(int i=0;i<steps;i++){
        V a=arch(PI*i/steps),b=arch(PI*(i+1)/steps);
        Mat roof(0x788786,.56f,.29f,1,wallFX);
        roof.color*=i%2?.91f:1;
        V e=X*30.4f;
        m.quad(p+a+e,p+b+e,p+b-e,p+a-e,roof);
        for(float sign:{-1.f,1.f})m.tri(p+e*sign+Z*8.9f,p+e*sign+a,p+e*sign+b,frame);
        if(!low && i%5==1)m.tube(p+a-e,p+a+e,.075f,frame,5);
    }
    V door=p+X*29.8f;
    m.box(door+Z*6,{1,58,12},shade);
    for(float s:{-1.f,1.f}){
        V panel=door+Y*(22*s);
        m.box(panel+V{.44f,0,6},{.28f,19,12},siding);
        m.box(panel+V{.60f,0,8},{.10f,18,2.3f},windows);
        if(!low) for(float y=-9;y<=9;y+=3)m.box(panel+V{.78f,y,6},{.15f,.14f,12},frame);
        m.box(p+V{0,s*39.13f,6},{49,.4f,2.8f},windows);
        if(!low)for(float x=-28;x<=28;x+=4)m.box(p+V{x,s*39.45f,4.4f},{.16f,.19f,9},frame);
    }
    m.box(door+V{.90f,0,12},{.6f,65,.4f},iron);
    for(int i=0;i<number;i++)m.box(door+V{.80f,(i-(number-1)*.5f)*3.2f,15.1f},{.1f,1.8f,3.8f},milk);
    for(int i=-2;i<=2;i++)m.box(p+V{i*10.f,0,19.f},{3,6,1.2f},iron);
    if(!low){
        m.box(door+V{.52f,0,8.65f},{.19f,26,.36f},iron);
        for(int i=-6;i<=6;i++){
            float y=i*1.92f;
            m.box(door+V{.55f,y,5.1f},{.12f,.081f,10.2f},frame);
        }
        for(float s:{-1.f,1.f}){
            for(float q:{-1.f,1.f})m.tube(door+V{.72f,s*19.f+q*7,1},door+V{.72f,s*19.f-q*7,7},.15f,frame,5);
            for(int k=-3;k<=3;k++){
                V base=p+V{8.f*k,39.58f*s,3.2f};
                m.box(base,{7.85f,.15f,.46f},milk);
                m.box(base-Z*.6f,{7.85f,.15f,.65f},Mat(0x3c545b));
            }
            V flood=door+V{1,32*s,12.65f};
            m.box(flood,{.48f,1.3f,.6f},iron);
            m.box(flood+X*.25f,{.10f,1.19f,.43f},amber);
        }
    }
}
void tower(Mesh& m,V p,bool low){
    Mat base(0xbab59c,.87f,0,1,wallFX),trim(0x555d5b,.67f,.23f);
    m.box(p+Z*7.7f,{13,14,15.6f},base);
    m.box(p+Z*2.7f+Y*12,{13,13,5.5f},base);
    m.box(p+Z*5.6f+Y*12,{14,14,.62f},trim);
    for(int i=0;i<3;i++){
        m.box(p+Z*(3.4f+5*i),{13.1f,14.1f,1.9f},windows);
        for(float x:{-6.f,-3.f,0.f,3.f,6.f})m.box(p+Z*(3.4f+5*i)+X*x,{.4f,14.35f,2},base);
    }
    m.box(p+Z*16,{17,18,1.65f},milk);
    for(int i=-4;i<4;i++)for(int j=0;j<2;j++) if((i+j)%2==0)
        m.box(p+V{i*2.1f+1.05f,-9.02f,15.6f+j*.78f},{2.1f,.10f,.8f},signal);
    m.box(p+Z*19.1f,{11,13,4.8f},Mat(0x2b5266,.18f,.40f));
    m.box(p+Z*21.6f,{13,15,.8f},trim);
    m.box(p+Z*22.2f,{9,6,1.1f},base);
    m.tube(p+Z*22,p+Z*32,.21f,iron);
    m.box(p+Z*32,{.4f,.4f,.5f},amber);
    if(!low){
        m.box(p+V{2.8f,-7.2f,1.75f},{2.5f,.5f,3.5f},iron);
        m.box(p+V{2.8f,-7.6f,3.65f},{3.5f,1.72f,.22f},trim);
        m.box(p+V{-2,-7.4f,11.38f},{3,.42f,2.1f},trim);
        m.tube(p+V{-2,-7.58f,11.4f},p+V{-2,-7.88f,11.4f},1.04f,milk,18);
        m.tube(p+V{-2,-7.91f,11.4f},p+V{-2,-7.91f,12.18f},.062f,black,4);
        m.tube(p+V{-2,-7.91f,11.4f},p+V{-2.49f,-7.91f,11.16f},.086f,black,4);
        m.box(p+V{0,-6.8f,1.1f},{13.6f,1,.41f},trim);
    }
    for(float d:{-1.f,1.f}){
        m.tube(p+V{0,0,25},p+V{4*d,0,22},.071f,iron);
        for(float i=-5.5f;i<=5.5f;i+=2.75f)m.box(p+V{i,d*6.53f,19.1f},{.23f,.2f,5},trim);
        for(float i=-6.5f;i<=6.5f;i+=2.6f)m.box(p+V{d*5.53f,i,19.1f},{.21f,.2f,5},trim);
        if(!low){
            m.tube(p+V{d*8,-8,18},p+V{d*8,8,18},.065f,iron);
            m.tube(p+V{-8,d*8,18},p+V{8,d*8,18},.065f,iron);
            for(float a=-8;a<=8;a+=2){
                m.tube(p+V{a,d*8,16},p+V{a,d*8,18},.06f,iron);
                m.tube(p+V{d*8,a,16},p+V{d*8,a,18},.06f,iron);
            }
        }
    }
}


void truck(Mesh& m,V p,bool tanker){
    Mat body(0x687052,.64f,.16f),tires(0x202021),cover(0x827c61,.92f);
    m.box(p+Z*.73f,{2.32f,5.75f,.39f},iron);
    m.box(p+V{0,-2.36f,1.26f},{1.78f,1.15f,.84f},body);
    m.box(p+V{0,-1.47f,1.61f},{2.28f,1.38f,1.64f},body);
    m.box(p+V{0,-1.47f,1.96f},{2.29f,1.40f,.60f},windows);
    m.box(p+V{0,-2.95f,1.2f},{.93f,.08f,.75f},iron);
    for(float side:{-1.f,1.f}){
        m.box(p+V{side*.76f,-2.85f,1.18f},{.22f,.24f,.21f},milk);
        for(float y:{-1.91f,1.77f,2.7f}){
            m.tube(p+V{.94f*side,y,.52f},p+V{1.28f*side,y,.52f},.52f,tires,10);
            m.tube(p+V{1.28f*side,y,.52f},p+V{1.32f*side,y,.52f},.24f,iron,8);
        }
    }
    if(tanker){
        m.tube(p+V{0,-.54f,1.87f},p+V{0,3.10f,1.87f},1.06f,Mat(0x9b8659,.61f,.22f),14);
        m.box(p+V{0,.23f,2.93f},{1,.63f,.21f},iron);
    }else{
        m.box(p+V{0,1.3f,1.32f},{2.48f,3.89f,.8f},body);
        m.box(p+V{0,1.3f,2.03f},{2.46f,3.83f,1.09f},cover);
    }
}
constexpr V sock{38,-606,18};
constexpr V light{1150,1450,62};
constexpr V station{-92,-391,18};
constexpr V sheds[]={{-155,-472,18},{-155,-302,18},{-155,-132,18}};
void details(Mesh& m){
    Generator random;
    instances.reserve(7);
    auto& lamps=instances.emplace_back();
    lamps.center={0,0,18};
    lamps.radius=797;
    auto& lightMesh=lamps.geometry;
    lightMesh.box(Z*.13f,{.48f,.44f,.24f},iron);
    lightMesh.box(Z*.29f,{.22f,.24f,.16f},yellow);
    lightMesh.box(Z*.40f,{.23f,.22f,.13f},amber);
    for(float side:{-1.f,1.f})for(int i=-20;i<=20;i++){
        V base{side*23.4f,39.6f*i,18};
        if(side<0 && (fabsf(base.y+595)<12 || fabsf(base.y+275)<12 || fabsf(base.y-110)<12)) continue;
        lamps.positions.push_back(base);
    }
    for(int color=0;color<2;color++){
        auto& drums=instances.emplace_back();
        drums.center={-121,-267,18.5f};
        drums.radius=175;
        drums.geometry.tube({},Z,.38f,color?iron:rusty,12);
        for(float b:{.2f,.8f})drums.geometry.tube(Z*b,Z*(b+.07f),.393f,milk,12);
    }
    for(int i=0;i<3;i++){
        V origin=sheds[i];
        truck(m,origin+V{47,-38,0},false);
        truck(m,origin+V{41,-39,0},true);
        for(int j=0;j<20;j++){
            V p=origin+V{32.f+float(j%5),34.f+float(j/5),0};
            instances[(i+j)%3?2:1].positions.push_back(p);
        }
    }
    for(float y=-825;y<820;y+=5){
        V p{-234,y,18};
        m.box(p+Z*1.14f,{.14f,.14f,2.4f},iron);
        for(float h:{.4f,1.34f,2.2f})m.box(p+V{0,2.5f,h},{.05f,5,.05f},iron);
    }
    for(int i=0;i<4;i++){
        auto& patch=instances.emplace_back();
        patch.center={0,-615.f+410*i,18};
        patch.radius=230;
        for(int k=0;k<8;k++){
            V p=rotate2(k*1.8f)*random(.1f,.32f);
            Mat straw(0xffffff,.94f,0,1,leafFX);
            straw.color=pigment(0x7d803d,0xcbbb65,random());
            patch.geometry.tri(p-X*.055f,p+X*.055f,p+V{random(-.12f,.12f),-.22f,random(.17f,.52f)},straw);
        }
    }
    for(int i=0;i<14400;i++){
        float x=random(24,92);
        float y=random(-820,815);
        if(i%2==0){
            if(fabsf(y+595)<25 || fabsf(y+275)<25 || fabsf(y-110)<25) continue;
            x=-random(24,58);
        }
        V root=surface(x,y,-.04f);
        instances[3+clamp(int((y+820)/410),0,3)].positions.push_back(root);
    }
}
void ring(Mesh& m,V p,V q,float a,float b,Mat material,int sides){
    for(int i=0;i<sides;i++){
        V u=rotate2(2*PI*i/sides),v=rotate2(2*PI*(i+1)/sides);
        m.quad(p+u*a,p+v*a,q+v*b,q+u*b,material);
    }
}
void beacon(Mesh& m,bool low){
    const int sides=low?14:32;
    Mat porcelain(0xfff9e6,.73f,0,1,wallFX),red(0xed3121,.62f,.035f),coping(0x333e46,.46f,.40f);
    m.tube(light-Z*2,light+Z*1.2f,9,Mat(0x7f827f),sides);
    for(int i=0;i<5;i++){
        float bottom=8.f*i;
        ring(m,light+Z*bottom,light+Z*(bottom+8),7.f-i*.56f,7.f-(i+1)*.56f,(i%2)?red:porcelain,sides);
        if(!low)for(float s:{-1.f,1.f}){
            m.box(light+V{s*(6.70f-i*.56f),0,bottom+4},{.6f,1.2f,2.2f},coping);
            m.box(light+V{0,s*(6.70f-i*.56f),bottom+4},{1.2f,.6f,2.2f},coping);
        }
    }
    m.box(light+V{0,-6.84f,2.35f},{2.25f,1,4.7f},iron);
    ring(m,light+Z*39,light+Z*41,4.35f,6.45f,coping,sides);
    m.tube(light+Z*41,light+Z*41.7f,6.45f,coping,sides);
    m.tube(light+Z*41.7f,light+Z*42.77f,3.85f,porcelain,sides);
    Mat lens=amber;
    lens.color*=4;
    m.tube(light+Z*42.77f,light+Z*48.2f,3.36f,lens,sides);
    m.tube(light+Z*48.2f,light+Z*49,4,coping,sides);
    ring(m,light+Z*49,light+Z*52,3.96f,.78f,red,sides);
    m.tube(light+Z*52,light+Z*55,.32f,coping,6);
    m.ball(light+Z*52.35f,{.8f,.8f,.8f},coping,8);
    if(!low)for(int i=0;i<20;i++){
        V u=rotate2(2*PI*i/20),v=rotate2(2*PI*(i+1)/20);
        m.tube(light+u*6+Z*41.6f,light+u*6+Z*43.1f,.085f,coping,5);
        m.tube(light+u*6+Z*43.1f,light+v*6+Z*43.1f,.085f,coping,5);
        if(i%2==0)m.tube(light+u*3.4f+Z*42,light+u*3.4f+Z*49,.18f,coping,5);
    }
}
void cottage(Mesh& m,V p,V size,Mat wall,Mat roof,bool low){
    float w=size.x*.5f+.53f,b=size.y*.5f+.53f,h=size.z,k=w*.48f;
    m.box(p+Z*((h-3)*.5f),size+Z*3,wall);
    for(float s:{-1.f,1.f}){
        V end=p+V{0,s*b,h},base=p+V{s*w,0,h-.3f},top=p+Z*(h+k);
        m.tri(end-X*w,end+X*w,end+Z*k,wall);
        m.quad(base-Y*b,base+Y*b,top+Y*b,top-Y*b,roof);
        if(!low){
            m.box(p+V{s*w*.53f,s*(b-.48f),h*.58f},{w*.53f,.36f,h*.37f},windows);
            for(float t=-.5f;t<=.5f;t+=.5f)
                m.box(p+V{s*(w-.47f),t*b,h*.55f},{.31f,b*.24f,h*.35f},windows);
        }
    }
    m.box(p+V{w*.36f,-b*.52f,h+k*.67f},{1.34f,1.3f,k*1.6f},wall);
    if(!low)m.box(p+V{0,-b+.46f,1.31f},{1.75f,.34f,2.75f},iron);
}
void road(Mesh& m,V from,V to,float width,float lift=.2f){
    V delta=to-from,side=unit(cross(delta,Z))*width*.5f;
    int steps=std::max(1,int(len(delta)/3));
    Mat dust(0xb8a281,.91f,0,1,rockFX);
    auto point=[&](V p){return surface(p.x,p.y,lift);};
    V a=point(from-side),b=point(from+side);
    for(int i=1;i<=steps;i++){
        V center=from+delta*(float(i)/steps);
        V c=point(center+side),d=point(center-side);
        if(std::min(std::min(a.z,b.z),std::min(c.z,d.z))>.83f)m.quad(a,b,c,d,dust);
        a=d;b=c;
    }
}
void eastHead(Mesh& m,bool low){
    beacon(m,low);
    cottage(m,{1117,1431,62},{14,22,6},milk,Mat(0xa14132),low);
    cottage(m,{1132,1415,62},{9,12,4},milk,Mat(0x504743),low);
    road(m,{1117,1418,0},{1148,1441,0},3.8f);
    V p{1117,1418,0};
    for(float y=1400;y>=345;y-=12){
        V q{headRoad(y),y,0};
        road(m,p,q,5.4f,.42f);
        p=q;
    }
    Generator random;
    for(int i=0;i<660;i++){
        V a=rotate2(random(0,2*PI));
        V q=V{1130,1120,0}+V{a.x*473,a.y*606,0}*random(.89f,1.18f);
        V b=ground(q.x,q.y);
        if(b.z<-23 || b.z>31 || b.y<870 || (low && i%4))continue;
        float r=random(4,17);
        Mat basalt(0x615d55,.95f,0,1,rockFX);
        basalt.color*=random(.61f,1.22f);
        V corner=b-Z*1.7f;
        for(int j=0;j<5;j++){
            V e=rotate2(2*PI*j/5+i),f=rotate2(2*PI*(j+1)/5+i);
            m.tri(corner+e*r,corner+f*r,corner+Z*(r*1.3f)+X*3,basalt);
            m.tri(corner+f*r,corner+e*r,corner-Z*(2*r),basalt);
        }
    }
}


constexpr V ship{-1383,2586,0};
constexpr float piers[]={2412,2500,2676,2762};
void hull(Mesh& m,V p,float beam,float length,float h,Mat upper){
    // Flared bow, round stern, a rust-red boot stripe and timber weather deck.
    constexpr float span[]={.47f,.87f,.98f,1,1,.97f,.74f,.43f,.013f};
    constexpr float stationY[]={-.5f,-.46f,-.39f,-.25f,.2f,.32f,.42f,.47f,.5f};
    auto frame=[&](int i,float side,float t){
        float sheer=1+sq(stationY[i]+.16f)*.38f;
        return p+V{side*span[i]*beam*(.45f+.05f*t),stationY[i]*length*(.972f+.028f*t),t*h*sheer};
    };
    for(int i=1;i<9;i++){
        for(float s:{-1.f,1.f}){
            m.quad(frame(i-1,s,-.4f),frame(i,s,-.4f),frame(i,s,.23f),frame(i-1,s,.23f),rusty);
            m.quad(frame(i-1,s,.23f),frame(i,s,.23f),frame(i,s,1),frame(i-1,s,1),upper);
        }
        m.quad(frame(i-1,-1,1),frame(i-1,1,1),frame(i,1,1),frame(i,-1,1),Mat(0x876f56));
    }
    for(int i:{0,8})m.quad(frame(i,-1,-.4f),frame(i,1,-.4f),frame(i,1,1),frame(i,-1,1),upper);
}
void freighter(Mesh& m,bool low){
    hull(m,ship,21,138,7.3f,Mat(0x30363c,.57f,.17f));
    Mat cabin(0xe1d8be,.72f,.08f),gold(0xca9651,.64f,.17f);
    m.box(ship+V{0,-7,11},{17,22,8},cabin);
    m.box(ship+V{0,-3,16},{14,11,5},cabin);
    m.box(ship+V{0,-1,19},{19,6,3},cabin);
    m.box(ship+V{0,-1,19.5f},{19.1f,6.14f,1.15f},windows);
    m.box(ship+V{0,-1,20.7f},{20,7,.54f},iron);
    V funnel=ship-Y*11;
    m.tube(funnel+Z*14,funnel+Z*24,3.8f,rusty,12);
    m.tube(funnel+Z*22,funnel+Z*23.75f,3.88f,milk,12);
    m.tube(funnel+Z*24,funnel+Z*26,3.8f,black,12);
    for(float y:{-49.f,-31.f,14.f,34.f,51.f}){
        V hold=ship+Y*y;
        m.box(hold+Z*8.75f,{13,12,2.4f},Mat(0x705745));
        for(int i=-2;i<=2;i++)m.box(hold+Z*10+Y*(i*2.35f),{13.1f,.21f,.31f},iron);
    }
    for(float y:{-40.f,24.f}){
        V p=ship+Y*y;
        m.tube(p+Z*7,p+Z*30,.58f,gold);
        m.tube(p+V{-5,0,26},p+V{5,0,26},.23f,gold);
        for(float s:{-1.f,1.f}){
            V end=p+V{s*4,s*14,19};
            m.tube(p+Z*9,end,.45f,gold,6);
            if(!low){
                m.tube(end,p+Z*28,.062f,iron,4);
                m.tube(end,end-Z*8,.071f,iron,4);
                m.tube(p+Z*27,p+V{s*9,0,8},.062f,iron,4);
            }
        }
    }
    if(!low){
        for(float s:{-1.f,1.f}){
            for(int i=0;i<19;i++)m.ball(ship+V{s*10.4f,-35.f+i*4,5.75f},{.16f,.48f,.48f},black,6);
            hull(m,ship+V{s*9,-11,11},2.1f,6.4f,1.44f,milk);
            m.tube(ship+V{s*9,-19,8},ship+V{s*9,-19,15},.14f,milk);
        }
    }
}
void crane(Mesh& m,V base,bool low){
    Mat ochre(0xc38332,.67f,.33f);
    for(float s:{-1.f,1.f})for(float t:{-1.f,1.f})
        m.tube(base+V{s*6,t*6,0},base+V{s*2,t*2,15},.87f,ochre,6);
    m.tube(base+Z*13,base+Z*16,6.4f,iron);
    m.box(base+V{-3,0,18.5f},{10,7,6},ochre);
    m.box(base+V{2.8f,-2,18.5f},{3,3,4},windows);
    m.box(base+V{-9,0,18},{7,8,7},iron);
    V top=base+V{-4,0,30},tip=base+V{28,0,40};
    for(float side:{-1.f,1.f}){
        m.tube(base+V{-6,side*3,20},top,.37f,ochre,6);
        V end=tip+Y*side;
        V a=base+V{0,3*side,16};
        m.tube(a,end,.44f,ochre,6);
        m.tube(a+Z*2,end+Z*2,.39f,ochre,6);
        m.tube(top,end,.13f,iron,4);
        if(!low)for(int i=0;i<14;i++){
            m.tube(mix(a,end,i/14.f)+Z*(2.f*(i%2)),mix(a,end,(i+1)/14.f)+Z*(2.f*((i+1)%2)),.22f,ochre,4);
        }
    }
    m.tube(tip,tip-Z*22,.13f,iron,4);
    m.box(tip-Z*23,{1.9f,1.3f,2},iron);
}
constexpr V arms[][3]={
    {{-1619,2296,0},{-1269,2308,0},{-1134,2491,0}},
    {{-1617,2880,0},{-1204,2831,0},{-1112,2650,0}}
};
void harbor(Mesh& m,bool low){
    Generator random;
    for(auto& jetty:arms){
        for(int i=1;i<3;i++){
            V a=jetty[i-1],b=jetty[i],side=unit(cross(b-a,Z));
            stripe(m,a+Z*3,b+Z*3,17,concrete);
            for(float q:{-1.f,1.f}){
                m.quad(a+side*q*8.5f+Z*3,b+side*q*8.5f+Z*3,b+side*q*13-Z*2,a+side*q*13-Z*2,iron);
                if(!low)for(int j=0;j<90;j++){
                    V p=mix(a,b,j/90.f)+side*q*random(9,14);
                    float r=random(2,5);
                    m.ball(p,{r*1.1f,r,r*.79f},Mat(0x605e56,.89f,0,1,rockFX),5);
                }
            }
        }
        m.tube(jetty[2]-Z*4,jetty[2]+Z*3,9,concrete);
        m.tube(jetty[2]+Z*3,jetty[2]+Z*12,2.45f,jetty[2].y<2550?signal:Mat(0x389661));
        m.tube(jetty[2]+Z*12,jetty[2]+Z*14,1.83f,amber);
    }
    m.box({-1615,2580,.5f},{130,421,8},concrete);
    for(float y:piers){
        m.box({-1483,y,2.65f},{172,27,2.5f},Mat(0x797064));
        for(int i=0;i<10;i++)for(float s:{-1.f,1.f})
            m.tube({-1560.f+i*18,y+s*12,-1},{-1560.f+i*18,y+s*12,5},1.35f,iron,6);
        crane(m,{-1421,y,4},low);
    }
    for(float x:{-1717.f,-1644.f})for(float y:{2417.f,2523.f,2629.f,2735.f}){
        int index=int((y-2416)/106)+(x<-1700?4:0);
        unsigned roofs[]={0x516063,0x69716c,0x793f2c,0x475357,0x863b2f,0x514b44,0x694035,0x77514a};
        unsigned walls[]={0xb9ae95,0xb3987c,0x9f9580,0x746e61};
        float h=10.f+float(index%4)*1.3f;
        cottage(m,{x,y,4.4f},{52,78,h},Mat(walls[index%4]),Mat(roofs[index],.72f,.24f,1,wallFX),low);
        m.box({x,y,h+16.9f},{2.5f,78.5f,.77f},iron);
        if(!low){
            for(int i=0;i<4;i++){
                V door{x+26.35f,y-25+17.f*i,9};
                m.box(door,{.24f,13,9},iron);
                m.box(door+V{1,0,4.67f},{3.6f,14,.21f},Mat(0x494848));
                for(int j=0;j<4;j++)m.box(door+V{.17f,-4.5f+3*j,2.52f},{.16f,2.6f,1.66f},windows);
                for(float s:{-1.f,1.f}){
                    V a{x+s*3,door.y-2.37f,h+15.78f},b{x+s*19,door.y-2.37f,h+7.82f};
                    m.quad(a,b,b+Y*4.74f,a+Y*4.74f,windows);
                }
            }
        }
    }
    // The customs road runs up the shelf behind the long sheds.
    road(m,{-1781,2350,0},{-1781,2810,0},10);
    for(float y:{2360.f,2470.f,2576.f,2682.f,2788.f})
        road(m,{-1781,y,0},{-1681,y,0},6);
    for(int i=0;i<128;i++){
        float x=random(-2035,-1807),y=random(2340,2830);
        V base=surface(x,y);
        if(base.z<4 || slope(x,y,8).z<.93f)continue;
        canopy(m,base,random(9,24),random(3,8),i%2?0x4e643a:0x5a6c38,random(-1,1),i%4==0,low);
    }
    for(float y:{2410.f,2701.f}){
        for(int i=0;i<12;i++){
            V p{-1580+float(i%3)*8,y+float(i/3)*14,6.99f};
            m.box(p,{7,11,5},i%3?Mat(0x996547):Mat(0x64716a));
        }
    }
    freighter(m,low);
    for(int i=0;i<11;i++){
        V p{-1533.f+float(i%4)*32,2440.f+float(i/4)*205,0};
        if(i>7)p.y-=105;
        hull(m,p,6.5f,22,2.3f,i%2?Mat(0x3e615b):Mat(0x814636));
        m.box(p+V{0,-2,4.1f},{5,5,4},milk);
        m.box(p+V{0,-2,5.12f},{5.1f,5.1f,1},windows);
        m.tube(p+V{0,1,2.2f},p+V{0,1,14},.24f,iron,6);
        m.tube(p+V{-3,1,11},p+V{3,1,11},.16f,iron,6);
    }
}
V valley(float u,float v,float lift=0){
    float x=u+v*.195f,y=v+6180-x*.14f;
    return surface(x,y,lift);
}
void cropland(Mesh& m,bool low){
    auto boundary=[&](V from,V to){
        int count=int(len(to-from)/(low?20:5));
        V p=from;
        Mat stone(0x8c8573,.91f,0,1,rockFX);
        V side=unit(cross(to-from,Z))*.64f;
        for(int i=1;i<=count;i++){
            V s=mix(from,to,i/float(count)),q=surface(s.x,s.y);
            V a=p+Z*1.6f,b=q+Z*1.6f;
            m.quad(a-side,a+side,b+side,b-side,stone);
            for(float f:{-1.f,1.f})m.quad(a+side*f,p+side*f-Z*.6f,q+side*f-Z*.6f,b+side*f,stone);
            p=q;
        }
    };
    for(int j=-6;j<=6;j++){
        float v=104.f*j;
        if(j==0 || j==-4 || j==4){
            road(m,valley(-1170,v),valley(531,v),8,.18f);
        }else boundary(valley(-918,v),valley(306,v));
    }
    for(int i=-6;i<=2;i++){
        float u=153.f*i;
        if(i==0 || i==-4 || i==-2){
            road(m,valley(u,-781),valley(u,819),7,.22f);
        }else boundary(valley(u,-624),valley(u,624));
    }
}
// The same house layout is used for collision registration, full meshes and distant roofs.
void village(Mesh* m,bool low){
    Generator random{seed+61};
    for(int i=-11;i<5;i++){
        if(i%4==0)continue;
        for(float side:{-1.f,1.f}){
            for(float v:{0.f,416.f,-416.f}){
                float u=i*76.5f;
                if(fabsf(fmodf(u,153))<3)u+=21;
                if(v!=0 && random()<.48f)continue;
                V p=valley(u+random(-5,5),v+side*random(18,34));
                V size{random(11,17),random(17,26),random(6.7f,11.2f)};
                unsigned roofs[]={0x805241,0x765445,0xa1523a,0x4f5659};
                Mat roof(roofs[int(random(0,4))],.8f,0,1,wallFX);
                if(m)cottage(*m,p,size,milk,roof,low);
                else block(p+Z*(size.z*.5f),size+Z*4);
            }
        }
    }
    V p=valley(-357,167);
    if(m){
        cottage(*m,p,{20,44,12},milk,Mat(0x56545a),low);
        m->box(p+V{0,-22,14},{11,11,29},milk);
        ring(*m,p+V{0,-22,28},p+V{0,-22,41},8,.2f,iron,4);
    }else{
        block(p+Z*7,{20,44,15});block(p+V{0,-22,17},{11,11,35});
    }
}
}

void initObstacles(){
    solids.clear();
    block(station+Z*11,{15,16,22});
    block(station+V{0,13,3},{13,13,6});
    for(V p:sheds){
        block(p+Z*6,{60,79,12});
        block(p+Z*14,{60,58,8});
        block(p+V{44,-39,1.5f},{9,7,3});
    }
    block(light+Z*12,{13,13,24});
    block(light+Z*36,{10,10,26});
    block({1117,1431,66},{14,22,8});
    block({1132,1415,65},{9,12,6});
    for(float x:{-1717.f,-1644.f})for(float y:{2417.f,2523.f,2629.f,2735.f})
        block({x,y,13},{52,78,19});
    block(ship+Z*4,{20,130,8});
    block(ship+V{0,-7,14},{16,22,14});
    block({-1615,2580,.5f},{130,421,8});
    for(float y:piers){
        block({-1483,y,2},{172,27,4});
        block({-1421,y,14},{13,13,20});
    }
    for(auto& jetty:arms)for(int i=1;i<3;i++){
        int n=int(len(jetty[i]-jetty[i-1])/12);
        for(int k=0;k<=n;k++)
            block(mix(jetty[i-1],jetty[i],k/float(n)),{18,18,6});
    }
    village(nullptr,false);
}
void buildWorld(){
    initObstacles();
    cells.clear();
    instances.clear();
    landscape();
    auto add=[](auto draw){
        Cell& cell=cells.emplace_back();
        draw(cell.high,false);
        draw(cell.low,true);
    };
    add(runway);
    add(apron);
    add([](Mesh& m,bool low){
        tower(m,station,low);
        for(int i=0;i<3;i++)hangar(m,sheds[i],low,i+1);
        if(!low)details(m);
    });
    add(eastHead);
    add(harbor);
    add(cropland);
    add([](Mesh& m,bool low){village(&m,low);});
    for(auto& cell:cells){
        V a{1e8f,1e8f,1e8f},b=-a;
        for(const auto& v:cell.high.v){
            a={std::min(a.x,v.p.x),std::min(a.y,v.p.y),std::min(a.z,v.p.z)};
            b={std::max(b.x,v.p.x),std::max(b.y,v.p.y),std::max(b.z,v.p.z)};
        }
        cell.center=(a+b)*.5f;
        cell.radius=len(b-a)*.5f+5;
    }
    std::erase_if(cells,[](const Cell& c){return c.high.v.empty();});
}
void windsock(Mesh& m,float time){
    V head=sock+Z*11;
    for(int i=0;i<7;i++)
        m.tube(sock+Z*(11.f*i/7),sock+Z*(11.f*(i+1)/7),.118f,i%2?signal:milk,7);
    m.tube(head,head+Z*2,.077f,iron,6);
    m.ball(head+Z*2.12f,{.22f,.22f,.20f},amber,8);
    auto point=[&](int j,int i){
        float t=j/12.f;
        float turn=time*4.3f-t*6;
        float wriggle=.58f*sinf(turn)+.83f*sinf(time*1.9f);
        V center=head+V{wriggle*t,-1.2f-6.25f*t,.69f-2.24f*t*t+.36f*t*sinf(turn)};
        float r=.91f-.56f*t;
        float a=2*PI*i/14;
        return center+V{cosf(a),-.43f*sinf(a)*t,sinf(a)}*r;
    };
    for(int i=0;i<14;i++){
        if(!(i%4))m.tube(head+Z*.85f,point(0,i),.034f,iron,4);
        for(int j=0;j<12;j++)m.quad(point(j,i),point(j,i+1),point(j+1,i+1),point(j+1,i),
                                  (j/2)%2?milk:Mat(0xf0481d));
    }
}

