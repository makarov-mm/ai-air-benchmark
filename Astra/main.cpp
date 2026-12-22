#include "scene.h"
#include "world.h"
#include <windows.h>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <chrono>
#include <string>
#include <fstream>

namespace {
using namespace std::chrono;
double seconds(){return duration<double>(steady_clock::now().time_since_epoch()).count();}
struct Buttons {
 bool held[256]{},pulse[256]{};
 void clear(){*this={};}
 bool take(int sc){bool v=pulse[sc];pulse[sc]=false;return v;}
 unsigned input(){
 constexpr int scan[]={17,31,80,72,30,32,16,18,48,57,19,34,33,15,46,47};
 unsigned mask=0;
 for(unsigned i=0;i<16;i++)if(i<10||i==15?held[scan[i]]:take(scan[i]))mask|=1u<<i;
 return mask;
 }
} keys;
Control control(unsigned m){
 auto key=[&](int i){return (m&i)?1.f:0.f;};
 return {key(1)-key(2),key(4)-key(8),key(32)-key(16),key(128)-key(64),
 bool(m&256),bool(m&512),bool(m&1024),bool(m&2048),bool(m&4096),bool(m&8192)};
}
bool running=true,automated=false,active=false;
Renderer renderer;
Interface ui;
Game game;
LRESULT CALLBACK events(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
 switch(msg){
 case WM_GETMINMAXINFO:{
 auto* limits=reinterpret_cast<MINMAXINFO*>(lp);
 limits->ptMaxTrackSize.x=std::max(limits->ptMaxTrackSize.x,8500L);
 limits->ptMaxTrackSize.y=std::max(limits->ptMaxTrackSize.y,8500L);
 return 0;}
 case WM_CLOSE:running=false;return 0;
 case WM_SIZE:renderer.dirty=true;return 0;
 case WM_ERASEBKGND:return 1;
 case WM_KILLFOCUS:
 keys.clear();active=false;
 if(!automated&&game.phase!=Ready&&game.phase<Victory)ui.pause=true;
 return 0;
 case WM_SETFOCUS:active=true;return 0;
 case WM_SYSKEYDOWN:if(wp==VK_F4){running=false;return 0;}break;
 case WM_KEYUP:case WM_KEYDOWN:{
 unsigned sc=(lp>>16)&255;
 if(msg==WM_KEYDOWN&&!keys.held[sc]&&!(lp&(1<<30)))keys.pulse[sc]=true;
 keys.held[sc]=msg==WM_KEYDOWN;return 0;}
 }
 return DefWindowProcW(hwnd,msg,wp,lp);
}
HWND window(int w,int h){
 SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
 WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.lpfnWndProc=events;wc.lpszClassName=L"BreakwaterFlight";wc.hCursor=LoadCursor(nullptr,IDC_ARROW);
 RegisterClassW(&wc);
 DWORD style=WS_OVERLAPPEDWINDOW;
 RECT work{};SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
 RECT r{0,0,w,h};AdjustWindowRectExForDpi(&r,style,false,0,GetDpiForSystem());
 int wide=r.right-r.left,high=r.bottom-r.top;
 int x=std::max(0L,(work.right-wide)/2),y=std::max(0L,(work.bottom-high)/2);
 if(w==GetSystemMetrics(SM_CXSCREEN)&&h==GetSystemMetrics(SM_CYSCREEN)){wide=w;high=h;style=WS_POPUP;}
 HWND wnd=CreateWindowExW(0,wc.lpszClassName,L"BREAKWATER   /   Harbor Patrol",style,x,y,wide,high,nullptr,nullptr,wc.hInstance,nullptr);
 if(!wnd)throw std::runtime_error("Window creation failed "+std::to_string(GetLastError()));
 SetWindowPos(wnd,nullptr,x,y,wide,high,SWP_NOZORDER|SWP_NOACTIVATE);
 return wnd;
}
struct Record{
 std::vector<std::pair<unsigned,unsigned>> events;
 size_t pos=0;unsigned held=0,previous=~0u;
 std::ofstream output;
 void reset(const Options& o){
  pos=held=0;previous=~0u;
  if(o.record){if(output.is_open())output.close();output.open("flight.txt");if(!output)throw std::runtime_error("Cannot create flight.txt");}
 }
 void load(const Options& o){
 if(!o.replay.empty()){
 std::ifstream in(o.replay);unsigned n,v;
 while(in>>n>>v)events.emplace_back(n,v);
 if(events.empty())throw std::runtime_error("Missing or invalid replay file");
 }}
 unsigned update(unsigned tick,unsigned live){
 unsigned value=live;
 if(!events.empty()){
 while(pos<events.size()&&events[pos].first<=tick)held=events[pos++].second;
 value=held;
 }
 if(output.is_open()&&value!=previous){output<<tick<<" "<<value<<"\n";previous=value;}
 return value;
 }
};
void benchmarkReport(std::vector<double>& times){
 if(times.empty())return;
 double elapsed=0;
 std::ofstream file("benchmark.csv");
 file<<"frame,milliseconds\n";
 int row=0;
 for(double t:times){elapsed+=t;file<<++row<<","<<t<<"\n";}
 std::sort(times.begin(),times.end());size_t n=times.size();
 char msg[512]{};
 snprintf(msg,sizeof(msg),"%s | %d x %d | %s | %zu frames | %.3f seconds | %.2f FPS | median %.3f ms | P99 %.3f ms",
 renderer.stats.device.c_str(),renderer.width,renderer.height,renderer.stats.present.c_str(),n,elapsed/1000,n*1000./elapsed,times[n/2],times[size_t(ceil(n*.99))-1]);
 printf("%s\n",msg);std::ofstream("benchmark.txt")<<msg<<"\n";
}
int execute(int argc,wchar_t** argv){
 Options o;
 wchar_t exe[32768]{};GetModuleFileNameW(nullptr,exe,32768);o.folder=std::filesystem::path(exe).parent_path().wstring();
 bool verifyFlight=false,verify=false,custom=false,snapshot=false;
 std::vector<int> renderTicks;size_t next=0;
 for(int i=1;i<argc;i++){
 std::wstring arg=argv[i];
 auto value=[&](){if(i+1>=argc)throw std::runtime_error("Missing command line value");return argv[++i];};
 if(arg==L"--tests")return runTests();
 if(arg==L"--benchmark")o.benchmark=true;
 else if(arg==L"--captures")o.captures=true;
 else if(arg==L"--width"){o.width=clamp(_wtoi(value()),320,8192);custom=true;}
 else if(arg==L"--height"){o.height=clamp(_wtoi(value()),240,8192);custom=true;}
 else if(arg==L"--shadows")o.shadow=clamp(_wtoi(value()),0,2);
 else if(arg==L"--clouds")o.cloud=clamp(_wtoi(value()),0,2);
 else if(arg==L"--reflections")o.reflection=clamp(_wtoi(value()),0,2);
 else if(arg==L"--record-input")o.record=true;
 else if(arg==L"--replay-input")o.replay=value();
 else if(arg==L"--verify-flight")verifyFlight=true;
 else if(arg==L"--verify-window")verify=true;
 else if(arg==L"--clean")ui.clean=true;
 else if(arg==L"--snap"){
 std::wstring list=value();size_t k=0;
 while(k<list.size()){
 size_t end=list.find(L',',k);
 renderTicks.push_back(int(std::round(_wtof(list.substr(k,end-k).c_str())*120)));
 if(end==std::wstring::npos)break;k=end+1;
 }
 snapshot=!renderTicks.empty();}
 else throw std::runtime_error("Unknown command line option");
 }
 bool staged=o.captures||o.benchmark;
 if(verifyFlight&&o.replay.empty())throw std::runtime_error("Specify an input log for the flight test");
 if((staged&&(!o.replay.empty()||snapshot||verify))||(o.captures&&o.benchmark))throw std::runtime_error("Choose a single mode");
 if(staged&&!custom){o.width=1920;o.height=1080;}
 if(!custom&&!staged&&(GetSystemMetrics(SM_CXSCREEN)<1650||GetSystemMetrics(SM_CYSCREEN)<960)){o.width=1280;o.height=720;}
 automated=staged||verify||snapshot||verifyFlight;
 o.uncapped=verifyFlight||o.benchmark;
 Record rec;rec.load(o);
 HWND hwnd=window(o.width,o.height);
 buildWorld();renderer.init(hwnd,o);
 game.reset();std::wstring path=o.folder+L"\\best.txt";
 if(!automated&&o.replay.empty())game.loadScore(path.c_str());
 Mesh dynamic,hud;View view;
 FixedClock clock;
 auto start=[&](){
 ui.pause=false;ui.cowling=ui.rear=ui.help=false;ui.selected=0;
 game.reset();game.start();view={};clock={};keys.clear();renderer.refresh=true;rec.reset(o);
 };
 if(!o.replay.empty())start();
 if(o.captures||snapshot||verify)std::filesystem::create_directories("captures");
 ShowWindow(hwnd,SW_SHOWNORMAL);
 unsigned count=0,fpsFrames=0,stepIndex=0,issued=~0u;
 double previous=seconds(),fpsTime=previous,epoch=previous,lastTime=0;
 bool timed=false,save=false;
 float readyTime=0;
 constexpr int marks[]={2,9,16,25,34,41,46,51,55,59};
 std::vector<double> durations;durations.reserve(50000);
 auto tick=[&](){
 unsigned input=rec.update(game.ticks,keys.input());
 if(input&16384)ui.cowling=!ui.cowling;ui.rear=(input&32768)!=0;
 Phase old=game.phase;game.tick(control(input));
 if(game.phase==Victory&&old!=Victory&&o.replay.empty()&&!automated)game.saveScore(path.c_str());
 };
 while(running){
 MSG message{};
 while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}
 if(!running)break;
 if(IsIconic(hwnd)){
 if(verify)ShowWindow(hwnd,SW_RESTORE);else{WaitMessage();previous=seconds();continue;}
 }
 if(renderer.dirty){renderer.resize();if(renderer.dirty){Sleep(12);continue;}}
 double now=seconds(),dt=now-previous;previous=now;
 if(now-fpsTime>=.45){renderer.stats.fps=float(fpsFrames/(now-fpsTime));fpsFrames=0;fpsTime=now;}
 if(verify&&issued!=count){
 issued=count;
 auto press=[&](int sc){SendMessageW(hwnd,WM_KEYDOWN,0,LPARAM(sc)<<16);SendMessageW(hwnd,WM_KEYUP,0,LPARAM(sc)<<16);};
 switch(count){
 case 1:press(28);break;
 case 2:press(46);break;
 case 3:if(!ui.cowling)throw std::runtime_error("Cowling input failed");press(1);stepIndex=game.ticks;break;
 case 4:if(!ui.pause||game.ticks!=stepIndex)throw std::runtime_error("Pause failed");press(1);SetWindowPos(hwnd,nullptr,0,0,1100,800,SWP_NOMOVE|SWP_NOZORDER);renderer.resize();break;
 case 5:ShowWindow(hwnd,SW_MINIMIZE);count++;continue;
 case 6:if(!ui.pause)press(1);break;
 case 7:press(80);press(28);break;
 case 8:if(ui.pause||game.time>1||ui.cowling)throw std::runtime_error("Restart failed");SendMessageW(hwnd,WM_KEYDOWN,0,LPARAM(47)<<16);break;
 case 9:if(!ui.rear)throw std::runtime_error("Rear view failed");SendMessageW(hwnd,WM_KEYUP,0,LPARAM(47)<<16);press(61);break;
 case 10:press(61);press(35);break;
 case 11:press(35);automated=false;SendMessageW(hwnd,WM_KILLFOCUS,0,0);automated=true;break;
 case 12:if(!ui.pause)throw std::runtime_error("Focus pause failed");press(72);press(28);break;
 default:break;
 }}
 if(keys.take(1)){
 if(automated&&!verify)break;
 ui.pause=!ui.pause;ui.selected=0;keys.clear();
 }
 if(keys.take(60))ui.clean=!ui.clean;
 if(keys.take(61))ui.diagnostics=!ui.diagnostics;
 if(keys.take(35))ui.help=!ui.help;
 if(keys.take(88))save=true;
 if(ui.pause){
 if(keys.take(72))ui.selected=(ui.selected+2)%3;
 if(keys.take(80))ui.selected=(ui.selected+1)%3;
 if(keys.take(28)){
 if(ui.selected==2){running=false;break;}
 if(ui.selected==1)start();else{keys.clear();ui.pause=false;}
 }
 }else if(keys.take(28)&&(game.phase==Ready||game.phase>=Victory))start();
 float alpha=1,sceneTime=game.time,delta=ui.pause?0:float(std::min(dt,.08));
 std::wstring file;
 if(staged){
 float t=0;
 if(o.captures)t=float(marks[next]);
 else{
 if(!timed&&now-epoch>=3.1){timed=true;epoch=lastTime=now;}
 if(timed)t=float(now-epoch);}
 stage(game,t);sceneTime=t;ui.cowling=t>=30&&t<38;
 if(o.captures){view.reset=true;renderer.refresh=true;file=L"captures/scene-"+std::to_wstring(marks[next])+L".bmp";}
 }else if(snapshot){
 renderer.refresh=true;
 int to=renderTicks[next];
 while(int(game.ticks)<to&&game.phase!=Ready){
 unsigned before=game.ticks;tick();if(game.ticks==before)break;
 if(game.ticks%2==0)view.update(game,ui,float(renderer.width)/renderer.height,1.f/60,1,game.time);
 }
 file=L"captures/flight-"+std::to_wstring(to)+L".bmp";sceneTime=game.time;
 auto& a=game.planes[0];printf("Tick %u | phase %d | %.0f %.0f %.1f | %.1f km/h | kills %d | hits %d | score %d | %s\n",game.ticks,game.phase,a.p.x,a.p.y,a.p.z,a.ias*3.6,game.kills,game.hits,game.score,game.reason);
 }else{
 auto& a=game.planes[0];
 bool idle=game.phase==Ready;
 if(verifyFlight){delta=1.f/24;dt=1./24;}
 renderer.stats.steps=clock.steps(dt,ui.pause||idle);
 renderer.stats.dropped=clock.dropped;
 if(idle&&!ui.pause){readyTime+=delta;a.prop[0]=fmodf(readyTime*83.8f,2*PI);}
 for(int i=0;i<renderer.stats.steps;i++)tick();
 sceneTime=idle?readyTime:game.time+game.after;alpha=clock.alpha();
 if(verify)file=L"captures/window-"+std::to_wstring(count)+L".bmp";
 if(save){file=L"frame-"+std::to_wstring(game.ticks)+L".bmp";save=false;}
 }
 if(!ui.pause&&o.replay.empty()&&!staged)ui.rear=keys.held[47];
 view.update(game,ui,float(renderer.width)/renderer.height,delta,alpha,sceneTime);
 view.geometry(dynamic,game,ui,alpha);
 drawHud(hud,game,view.camera,ui,renderer.stats,renderer.width,renderer.height);
 renderer.stats.cpu=float((seconds()-now)*1000);
 if(!renderer.draw(view.camera,dynamic,hud,file))continue;
 count++;fpsFrames++;
 if(verifyFlight&&(game.phase==Victory||game.after>=4||game.ticks>120*1000)){
 printf("Rendered input flight: %u frames, %u ticks, %.2f seconds simulated, %d kills, %d points, %s\n",count,game.ticks,game.time,game.kills,game.score,game.phase==Victory?"Victory":game.reason);
 break;}
 if(o.benchmark&&timed){
 double end=seconds();durations.push_back((end-lastTime)*1000);lastTime=end;
 if(end-epoch>=60){benchmarkReport(durations);break;}
 }
 if(o.captures&&++next==std::size(marks))break;
 if(snapshot&&++next==renderTicks.size())break;
 if(verify&&count>12)throw std::runtime_error("Exit menu failed");
 }
 renderer.shutdown();DestroyWindow(hwnd);
 if(verify)printf("Window sequence completed in %u frames\n",count);
 return renderer.stats.errors||(verifyFlight&&game.phase!=Victory)?2:0;
}
}
int wmain(int argc,wchar_t** argv){
 try{return execute(argc,argv);}
 catch(const std::exception& e){fprintf(stderr,"BREAKWATER error: %s\n",e.what());return 1;}
}

