// Inspect large uncompressed game captures without any image libraries.
// Build with cl /std:c++latest /W4 /EHsc /O2 /utf-8 tools\preview.cpp
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

namespace {
using Byte = unsigned char;
using Bytes = std::vector<Byte>;
using U = std::uint32_t;
U little(const Byte* p) {
    return U(p[0]) | U(p[1]) << 8 | U(p[2]) << 16 | U(p[3]) << 24;
}
void big(Bytes& out, U n) {
    for (int i = 3; i >= 0; --i) out.push_back(Byte(n >> (8 * i)));
}
void chunk(Bytes& png,const char* tag,const Bytes& data) {
    big(png,U(data.size()));
    size_t i = png.size();
    png.insert(png.end(),tag,tag+4);
    png.insert(png.end(),data.begin(),data.end());
    U crc = 0xffffffff;
    for (;i < png.size(); ++i) {
        crc ^= png[i];
        for(int j=0;j<8;j++) crc=(crc>>1)^((crc&1)?0xedb88320u:0);
    }
    big(png,~crc);
}
Bytes encode(const Bytes& rows,U width,U height) {
    Bytes png{137,80,78,71,13,10,26,10},header;
    big(header,width);
    big(header,height);
    header.insert(header.end(),{8,2,0,0,0});
    chunk(png,"IHDR",header);
    // Stored DEFLATE blocks inside a zlib stream.
    Bytes out{0x78,1};
    U a=1,b=0;
    size_t offset=0;
    while(offset<rows.size()){
        U count=U(std::min<size_t>(65535,rows.size()-offset));
        out.push_back(offset+count==rows.size()?1:0);
        out.insert(out.end(),{Byte(count),Byte(count>>8),Byte(~count),Byte((~count)>>8)});
        for(U j=0;j<count;++j){
            Byte c=rows[offset++];
            out.push_back(c);
            a=(a+c)%65521;
            b=(b+a)%65521;
        }
    }
    big(out,(b<<16)|a);
    chunk(png,"IDAT",out);
    chunk(png,"IEND",{});
    return png;
}
int convert(const wchar_t* source,const wchar_t* output,int size) {
    std::ifstream input(source,std::ios::binary);
    if(!input) return 2;
    Bytes file{std::istreambuf_iterator<char>(input),{}};
    const Byte* p=file.data();
    if(file.size()<54 || p[0]!='B' || p[1]!='M' || little(p+30)!=0) return 3;
    size_t offset=little(p+10);
    int w=int(little(p+18)),h=int(little(p+22)),n=p[28]/8;
    if(w<1 || w>16384 || !h || h>16384 || h< -16384 || (n!=3 && n!=4))return 4;
    bool flip=h>0;
    h=std::abs(h);
    size_t pitch=(w*n+3)&~3;
    if(offset+pitch*h>file.size())return 5;
    int width=std::clamp(size,1,w),height=std::max(1,(h*width+w/2)/w);
    Bytes rows;
    rows.reserve(size_t(width*3+1)*height);
    for(int y=0;y<height;y++){
        rows.push_back(0);
        for(int x=0;x<width;x++){
            float left=float(x*w)/width,right=float((x+1)*w)/width;
            float top=float(y*h)/height,bottom=float((y+1)*h)/height;
            float rgb[3]{},area=0;
            for(int j=int(top);j<std::min(float(h),bottom);j++)
                for(int i=int(left);i<std::min(float(w),right);i++){
                    float weight=(std::min(right,float(i+1))-std::max(left,float(i)))
                                *(std::min(bottom,float(j+1))-std::max(top,float(j)));
                    const Byte* color=p+offset+(flip?h-1-j:j)*pitch+i*n;
                    for(int c=0;c<3;c++)rgb[c]+=color[2-c]*weight;
                    area+=weight;
                }
            for(float c:rgb)rows.push_back(Byte(c/area+.5f));
        }
    }
    Bytes png=encode(rows,width,height);
    std::ofstream out(output,std::ios::binary);
    out.write(reinterpret_cast<const char*>(png.data()),std::streamsize(png.size()));
    if(!out) return 6;
    std::printf("Preview written at %d x %d\n",width,height);
    return 0;
}
}
int wmain(int argc,wchar_t** argv){
    if(argc!=4){
        std::puts("Usage: preview source.bmp output.png width");
        return 1;
    }
    int result=convert(argv[1],argv[2],_wtoi(argv[3]));
    if(result)std::printf("Preview conversion failed. Error %d\n",result);
    return result;
}
