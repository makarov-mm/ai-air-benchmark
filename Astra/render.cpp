#include "render.h"
#include "world.h"
#include "clouds.h"
#include <windows.h>
#include <vulkan/vulkan.h>
#include <cstdio>
#include <stdexcept>
#include <thread>
#include <cstring>
#include <bit>
#include <fstream>
#include <filesystem>
namespace {
constexpr VkFormat HDR=VK_FORMAT_R16G16B16A16_SFLOAT, DEPTH=VK_FORMAT_D32_SFLOAT;
constexpr VkImageLayout sampled=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, color=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, depth=VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, dst=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, src=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, undef=VK_IMAGE_LAYOUT_UNDEFINED;
constexpr uint32_t frames=2;
using U=uint32_t;
struct Image{
 VkImage im{}; VkDeviceMemory memory{}; VkImageView view{};
 U w=0,h=0; bool z=false; U mips=1,layers=1;
 VkImageLayout layout=undef;
};
struct Buffer{VkBuffer b{};VkDeviceMemory memory{};void* ptr{};VkDeviceSize size{};};
struct Frame{Buffer dynamic;VkSemaphore acquire{};VkFence fence{};VkCommandBuffer cmd{};bool stamp=false;};
struct Batch{U start=0,count=0;};
struct Block{V p;float r;Batch nearMesh,farMesh;};
struct State{
 Options opt;
 HWND hwnd{};
 VkInstance inst{}; VkSurfaceKHR surface{}; VkPhysicalDevice physical{}; VkDevice dev{};
 VkPhysicalDeviceProperties props{};
 VkDebugUtilsMessengerEXT debug{};
 VkQueue queue{};U family{};VkCommandPool pool{};VkCommandBuffer cmd{};
 VkSwapchainKHR swap{}; VkSurfaceFormatKHR format{};
 std::vector<Image> back;
 std::vector<VkSemaphore> present;
 VkDescriptorPool descPool{};VkDescriptorSetLayout schema{};VkDescriptorSet set{};
 VkPipelineLayout layout{};
 VkPipeline opaque{},transparent{},probe{},shadow{},sky{},cloud{},meter{},post{},hud{};
 VkQueryPool queries{};
 VkSampler linear{},repeat{},nearest{},compare{};
 Image hdr,overlay,adapt,z,clouds,noise,maps,cube,cubeZ,shadows[2];
 VkImageView faces[6]{};
 Buffer world,readback,translations;
 struct Cluster {Batch batch;U offset,count;V center;float radius;};
 std::vector<Cluster> clusters;
 Frame f[frames]{};
 std::vector<Block> blocks;Batch ocean;
 U index{},face{};int shadowSize=0,cubeSize=0;
 Stats* stats{};
};
State g;
void check(VkResult r,const char* op){
 if(r!=VK_SUCCESS)throw std::runtime_error(std::string("Vulkan operation failed (")+std::to_string(r)+") "+op);
}
#define VK(f) check((f),#f)
VKAPI_ATTR VkBool32 VKAPI_CALL validation(VkDebugUtilsMessageSeverityFlagBitsEXT level,VkDebugUtilsMessageTypeFlagsEXT,const VkDebugUtilsMessengerCallbackDataEXT* data,void*){
 if(level>=VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)g.stats->errors++;
 fprintf(stderr,"Validation %d %s\n",data->messageIdNumber,data->pMessage);return VK_FALSE;
}
U memoryType(U mask,VkMemoryPropertyFlags flags){
 VkPhysicalDeviceMemoryProperties prop;vkGetPhysicalDeviceMemoryProperties(g.physical,&prop);
 for(U i=0;i<prop.memoryTypeCount;i++)if((mask&(1u<<i))&&(prop.memoryTypes[i].propertyFlags&flags)==flags)return i;
 throw std::runtime_error("No suitable Vulkan memory type");
}
VkDeviceMemory allocate(VkMemoryRequirements r,bool host){
 VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};a.allocationSize=r.size;
 a.memoryTypeIndex=memoryType(r.memoryTypeBits,host?VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT:VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
 VkDeviceMemory m;VK(vkAllocateMemory(g.dev,&a,nullptr,&m));return m;
}
Buffer buffer(VkDeviceSize size,VkBufferUsageFlags usage,bool host=true){
 Buffer b;b.size=size;
 VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};info.size=size;info.usage=usage;
 VK(vkCreateBuffer(g.dev,&info,nullptr,&b.b));VkMemoryRequirements req;
 vkGetBufferMemoryRequirements(g.dev,b.b,&req);b.memory=allocate(req,host);
 VK(vkBindBufferMemory(g.dev,b.b,b.memory,0));if(host)VK(vkMapMemory(g.dev,b.memory,0,size,0,&b.ptr));return b;
}
void release(Buffer& b){
 if(b.ptr)vkUnmapMemory(g.dev,b.memory);vkDestroyBuffer(g.dev,b.b,nullptr);vkFreeMemory(g.dev,b.memory,nullptr);b={};
}
VkImageSubresourceRange range(const Image& a,U mip=0,U levels=VK_REMAINING_MIP_LEVELS,U layer=0,U layers=VK_REMAINING_ARRAY_LAYERS){
 return {U(a.z?VK_IMAGE_ASPECT_DEPTH_BIT:VK_IMAGE_ASPECT_COLOR_BIT),mip,levels,layer,layers};
}
VkImageView view(const Image& a,VkFormat format,VkImageViewType type=VK_IMAGE_VIEW_TYPE_2D,U face=0){
 VkImageViewCreateInfo v{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};v.viewType=type;v.format=format;v.image=a.im;
 v.subresourceRange=type==VK_IMAGE_VIEW_TYPE_2D?range(a,0,1,face,1):range(a);
 VkImageView o;VK(vkCreateImageView(g.dev,&v,nullptr,&o));return o;
}
Image image(U w,U h,VkFormat format,U layers=1,U levels=1,U d=1,bool texture=false){
 Image a;a.z=format==DEPTH;a.w=w;a.h=h;a.layers=layers;a.mips=levels;
 VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};ci.extent={w,h,d};ci.mipLevels=levels;
 ci.imageType=d>1?VK_IMAGE_TYPE_3D:VK_IMAGE_TYPE_2D;
 ci.format=format;ci.arrayLayers=layers;ci.samples=VK_SAMPLE_COUNT_1_BIT;
 ci.usage=VK_IMAGE_USAGE_SAMPLED_BIT|(texture?VK_IMAGE_USAGE_TRANSFER_DST_BIT:a.z?VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT:VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
 if(levels>1)ci.usage|=VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
 if(layers==6)ci.flags=VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
 VK(vkCreateImage(g.dev,&ci,nullptr,&a.im));VkMemoryRequirements req;vkGetImageMemoryRequirements(g.dev,a.im,&req);
 a.memory=allocate(req,false);VK(vkBindImageMemory(g.dev,a.im,a.memory,0));
 a.view=view(a,format,d>1?VK_IMAGE_VIEW_TYPE_3D:layers==6?VK_IMAGE_VIEW_TYPE_CUBE:VK_IMAGE_VIEW_TYPE_2D);return a;
}
void release(Image& a){
 vkDestroyImageView(g.dev,a.view,nullptr);
 if(a.memory){vkDestroyImage(g.dev,a.im,nullptr);vkFreeMemory(g.dev,a.memory,nullptr);}a={};
}
void transition(Image& a,VkImageLayout from,VkImageLayout to,VkImageSubresourceRange sub){
 VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
 b.oldLayout=from;b.newLayout=to;b.image=a.im;b.subresourceRange=sub;
 b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
 b.srcAccessMask=from==undef?0:VK_ACCESS_MEMORY_WRITE_BIT|VK_ACCESS_MEMORY_READ_BIT;
 b.dstAccessMask=VK_ACCESS_MEMORY_WRITE_BIT|VK_ACCESS_MEMORY_READ_BIT;
 vkCmdPipelineBarrier(g.cmd,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,0,nullptr,0,nullptr,1,&b);
}
void layout(Image& a,VkImageLayout to){transition(a,a.layout,to,range(a));a.layout=to;}
void mips(Image& a,U first=0,U count=1,U depthSize=1){
 for(U i=1;i<a.mips;i++){
 transition(a,dst,src,range(a,i-1,1,first,count));
 VkImageBlit blit{};blit.srcSubresource={VK_IMAGE_ASPECT_COLOR_BIT,i-1,first,count};blit.dstSubresource={VK_IMAGE_ASPECT_COLOR_BIT,i,first,count};
 auto dims=[&](U k)->VkOffset3D{return {int(std::max(1u,a.w>>k)),int(std::max(1u,a.h>>k)),int(std::max(1u,depthSize>>k))};};
 blit.srcOffsets[1]=dims(i-1);blit.dstOffsets[1]=dims(i);
 vkCmdBlitImage(g.cmd,a.im,src,a.im,dst,1,&blit,VK_FILTER_LINEAR);
 transition(a,src,sampled,range(a,i-1,1,first,count));
 }
 transition(a,dst,sampled,range(a,a.mips-1,1,first,count));a.layout=sampled;
}
void begin(VkCommandBuffer cmd){
 g.cmd=cmd;VK(vkResetCommandBuffer(cmd,0));VkCommandBufferBeginInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};info.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;VK(vkBeginCommandBuffer(cmd,&info));
}
void uploadNow(){
 VK(vkEndCommandBuffer(g.cmd));VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&g.cmd;
 VK(vkQueueSubmit(g.queue,1,&submit,VK_NULL_HANDLE));VK(vkQueueWaitIdle(g.queue));
}
void staticData(){
 std::vector<Vertex> water;
 auto point=[&](int i,int j){float x=i*.025f,y=j*.025f;return V{x*x*x*44000,y*y*y*44000,0};};
 for(int i=-40;i<40;i++)for(int j=-40;j<40;j++){
 auto add=[&](int x,int y){water.push_back({point(x,y),Z,Mat(0xffffff,.1f,0,1,9)});};
 add(i,j);add(i+1,j);add(i+1,j+1);add(i,j);add(i+1,j+1);add(i,j+1);
 }
 U total=U(water.size());for(auto& cell:cells)total+=U(cell.high.v.size()+cell.low.v.size());
 size_t offsets=1;
 for(auto& inst:instances){total+=U(inst.geometry.v.size());offsets+=inst.positions.size();}
 g.translations=buffer(offsets*sizeof(V),VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
 *(V*)g.translations.ptr={};
 printf("Static geometry: %u triangles, %zu spatial cells\n",total/3,cells.size());
 VkDeviceSize bytes=sizeof(Vertex)*total;
 g.world=buffer(bytes,VK_BUFFER_USAGE_TRANSFER_DST_BIT|VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,false);
 Buffer staging=buffer(std::min<VkDeviceSize>(bytes,32ull<<20),VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
 U offset=0,used=0;
 auto flush=[&](){
 if(!used)return;
 begin(g.f[0].cmd);
 VkBufferCopy copy{0,(offset-used)*sizeof(Vertex),used*sizeof(Vertex)};
 vkCmdCopyBuffer(g.cmd,staging.b,g.world.b,1,&copy);uploadNow();used=0;
 };
 auto stash=[&](std::vector<Vertex>& v){
 Batch b{offset,U(v.size())};U start=0;
 while(start<b.count){U n=std::min(b.count-start,U(staging.size/sizeof(Vertex))-used);
 memcpy((Vertex*)staging.ptr+used,v.data()+start,n*sizeof(Vertex));offset+=n;used+=n;start+=n;if(n==0)flush();}
 std::vector<Vertex>().swap(v);return b;
 };
 g.ocean=stash(water);
 for(auto& c:cells){auto a=stash(c.high.v),b=stash(c.low.v);g.blocks.push_back({c.center,c.radius,a,b});}
 U start=1;
 for(auto& inst:instances){
 auto& copies=inst.positions;U count=U(copies.size());
 memcpy((V*)g.translations.ptr+start,copies.data(),count*sizeof(V));
 g.clusters.push_back({stash(inst.geometry.v),start,count,inst.center,inst.radius});start+=count;
 }
 flush();release(staging);
}
void textureData(){
 constexpr U N=128,S=2048;
 g.noise=image(N,N,VK_FORMAT_R8G8B8A8_UNORM,1,8,N,true);
 g.maps=image(S,S,VK_FORMAT_R32G32_SFLOAT,1,1,1,true);
 Buffer data=buffer(N*N*N*4+S*S*8,VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
 unsigned char* pixels=(unsigned char*)data.ptr;
 float* heights=(float*)(pixels+N*N*N*4);
 uint32_t seed=19440817;
 for(U i=0;i<N*N*N;i++)for(int j=0;j<3;j++){seed=1664525u*seed+1013904223;pixels[4*i+j]=(unsigned char)(seed>>24);}
 auto fractal=[&](int x,int y,int z,int scale){
 auto noise=[&](int a,int b,int c){
 int mask=int(N)/scale-1;
 return pixels[4*((a&mask)+N*((b&mask)+N*(c&mask)))]+0.f;};
 int i=x/scale,j=y/scale,k=z/scale;
 auto smooth=[&](int q){float a=float(q%scale)/scale;return a*a*(3-2*a);};
 float u=smooth(x),v=smooth(y),w=smooth(z);
 auto slab=[&](int t){return mix(mix(noise(i,j,t),noise(i+1,j,t),u),mix(noise(i,j+1,t),noise(i+1,j+1,t),u),v);};
 return mix(slab(k),slab(k+1),w);
 };
 std::vector<std::thread> jobs;
 for(U t=0;t<8;t++)jobs.emplace_back([&,t]{
 for(U z=t;z<N;z+=8)for(U y=0;y<N;y++)for(U x=0;x<N;x++){
 float val=0,weight=.53f;
 for(int k=16;k;k/=2){val+=weight*fractal(x,y,z,k);weight*=.48f;}
 pixels[4*(x+N*(y+N*z))+3]=(unsigned char)clamp(val,0,255);}
 for(U j=t;j<S;j+=8)for(U i=0;i<S;i++){float x=(float(i)+.5f)*8-8192,y=(float(j)+.5f)*8-8192;
 heights[2*(i+j*S)]=terrain(x,y+3500);
 heights[2*(i+j*S)+1]=weather(x*2,y*2);}
 });
 for(auto& worker:jobs)worker.join();
 begin(g.f[0].cmd);
 for(Image* a:{&g.noise,&g.maps}){
 layout(*a,dst);VkBufferImageCopy copy{};copy.bufferOffset=a==&g.noise?0:N*N*N*4;
 copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.imageExtent={a->w,a->h,a==&g.noise?N:1};
 vkCmdCopyBufferToImage(g.cmd,data.b,a->im,dst,1,&copy);mips(*a,0,1,copy.imageExtent.depth);
 }
 uploadNow();release(data);
}
VkShaderModule shader(const char* name){
 std::ifstream in(std::filesystem::path(g.opt.folder)/(std::string(name)+".spv"),std::ios::binary|std::ios::ate);
 if(!in)throw std::runtime_error(std::string("Cannot open shader ")+name);
 size_t size=size_t(in.tellg());std::vector<U> bin(size/4);in.seekg(0);in.read((char*)bin.data(),size);
 VkShaderModuleCreateInfo s{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};s.pCode=bin.data();s.codeSize=size;
 VkShaderModule mod;VK(vkCreateShaderModule(g.dev,&s,nullptr,&mod));return mod;
}
VkPipeline pipeline(const char* name,bool mesh,bool test,bool write,bool blend,VkFormat format=HDR){
 VkPipelineShaderStageCreateInfo stages[2]{};
 for(int i=0;i<(name?2:1);i++){
 auto& s=stages[i];s.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;s.stage=i?VK_SHADER_STAGE_FRAGMENT_BIT:VK_SHADER_STAGE_VERTEX_BIT;
 s.pName="main";s.module=shader(i?name:mesh?"mesh.vert":"full.vert");
 }
 VkVertexInputBindingDescription binding[]={{0,sizeof(Vertex),VK_VERTEX_INPUT_RATE_VERTEX},{1,sizeof(V),VK_VERTEX_INPUT_RATE_INSTANCE}};
 VkVertexInputAttributeDescription attr[]={{0,0,VK_FORMAT_R32G32B32_SFLOAT,0},{1,0,VK_FORMAT_R32G32B32_SFLOAT,12},{2,0,VK_FORMAT_R32G32B32_SFLOAT,24},{3,0,VK_FORMAT_R32G32B32A32_SFLOAT,36},{4,1,VK_FORMAT_R32G32B32_SFLOAT,0}};
 VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
 if(mesh){vi.vertexBindingDescriptionCount=2;vi.pVertexBindingDescriptions=binding;vi.vertexAttributeDescriptionCount=5;vi.pVertexAttributeDescriptions=attr;}
 VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
 VkPipelineViewportStateCreateInfo vs{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};vs.viewportCount=vs.scissorCount=1;
 VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};rs.lineWidth=1;rs.cullMode=VK_CULL_MODE_NONE;
 VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
 VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};ds.depthTestEnable=test;ds.depthWriteEnable=write;ds.depthCompareOp=VK_COMPARE_OP_GREATER_OR_EQUAL;
 VkPipelineColorBlendAttachmentState a{};a.colorWriteMask=15;a.blendEnable=blend;a.srcColorBlendFactor=VK_BLEND_FACTOR_SRC_ALPHA;a.dstColorBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;a.srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE;a.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
 VkPipelineColorBlendStateCreateInfo cs{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};cs.attachmentCount=name?1:0;cs.pAttachments=&a;
 VkDynamicState dyn[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
 VkPipelineDynamicStateCreateInfo dyns{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};dyns.dynamicStateCount=2;dyns.pDynamicStates=dyn;
 VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};rendering.colorAttachmentCount=cs.attachmentCount;rendering.pColorAttachmentFormats=&format;rendering.depthAttachmentFormat=test?DEPTH:VK_FORMAT_UNDEFINED;
 VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};ci.pNext=&rendering;ci.layout=g.layout;ci.pStages=stages;ci.stageCount=name?2:1;ci.pVertexInputState=&vi;ci.pInputAssemblyState=&ia;ci.pViewportState=&vs;ci.pRasterizationState=&rs;ci.pMultisampleState=&ms;ci.pDepthStencilState=&ds;ci.pColorBlendState=&cs;ci.pDynamicState=&dyns;
 VkPipeline out;VK(vkCreateGraphicsPipelines(g.dev,{},1,&ci,nullptr,&out));
 for(auto& s:stages)vkDestroyShaderModule(g.dev,s.module,nullptr);return out;
}
VkSampler sampler(bool linear,bool repeat=false,bool compare=false){
 VkSamplerCreateInfo s{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
 s.magFilter=s.minFilter=linear?VK_FILTER_LINEAR:VK_FILTER_NEAREST;
 s.addressModeU=s.addressModeV=s.addressModeW=repeat?VK_SAMPLER_ADDRESS_MODE_REPEAT:VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
 s.mipmapMode=linear?VK_SAMPLER_MIPMAP_MODE_LINEAR:VK_SAMPLER_MIPMAP_MODE_NEAREST;s.maxLod=12;
 s.compareEnable=compare;s.compareOp=VK_COMPARE_OP_GREATER_OR_EQUAL;
 s.anisotropyEnable=repeat;s.maxAnisotropy=4;
 VkSampler out;VK(vkCreateSampler(g.dev,&s,nullptr,&out));return out;
}
void descriptors(){
 VkDescriptorSetLayoutBinding bindings[10]{};
 for(U i=0;i<10;i++)bindings[i]={i,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
 VkDescriptorSetLayoutCreateInfo schema{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};schema.bindingCount=10;schema.pBindings=bindings;
 VK(vkCreateDescriptorSetLayout(g.dev,&schema,nullptr,&g.schema));
 VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,10};
 VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};pool.maxSets=1;pool.poolSizeCount=1;pool.pPoolSizes=&size;VK(vkCreateDescriptorPool(g.dev,&pool,nullptr,&g.descPool));
 VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};alloc.descriptorPool=g.descPool;alloc.pSetLayouts=&g.schema;alloc.descriptorSetCount=1;
 VK(vkAllocateDescriptorSets(g.dev,&alloc,&g.set));
 VkPushConstantRange pc{VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,0,sizeof(Camera)};
 VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};layoutInfo.setLayoutCount=1;layoutInfo.pSetLayouts=&g.schema;layoutInfo.pushConstantRangeCount=1;layoutInfo.pPushConstantRanges=&pc;
 VK(vkCreatePipelineLayout(g.dev,&layoutInfo,nullptr,&g.layout));
 g.linear=sampler(true);g.repeat=sampler(true,true);g.nearest=sampler(false);g.compare=sampler(true,false,true);
}
void connect(){
 VkDescriptorImageInfo images[]={{g.repeat,g.noise.view,sampled},{g.linear,g.maps.view,sampled},{g.compare,g.shadows[0].view,sampled},{g.compare,g.shadows[1].view,sampled},{g.linear,g.cube.view,sampled},{g.linear,g.hdr.view,sampled},{g.nearest,g.z.view,sampled},{g.linear,g.clouds.view,sampled},{g.linear,g.overlay.view,sampled},{g.nearest,g.adapt.view,sampled}};
 VkWriteDescriptorSet writes[10]{};
 for(U i=0;i<10;i++)writes[i]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,g.set,i,0,1,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,&images[i],nullptr,nullptr};
 vkUpdateDescriptorSets(g.dev,10,writes,0,nullptr);
}
void dropTargets(){
 release(g.hdr);release(g.overlay);release(g.z);release(g.clouds);release(g.readback);
 for(auto& a:g.back)release(a);
 for(auto s:g.present)vkDestroySemaphore(g.dev,s,nullptr);
 g.present.clear();g.back.clear();
 vkDestroySwapchainKHR(g.dev,g.swap,nullptr);g.swap=nullptr;
}
void initDevice(){
 VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};app.pApplicationName="BREAKWATER";app.apiVersion=VK_API_VERSION_1_3;
 const char* ext[]={"VK_KHR_surface","VK_KHR_win32_surface","VK_EXT_debug_utils"};
 VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};ci.pApplicationInfo=&app;ci.enabledExtensionCount=2;ci.ppEnabledExtensionNames=ext;
 U n=0;
#ifdef _DEBUG
 const char* layer="VK_LAYER_KHRONOS_validation";vkEnumerateInstanceLayerProperties(&n,nullptr);
 std::vector<VkLayerProperties> layers(n);vkEnumerateInstanceLayerProperties(&n,layers.data());
 for(auto& l:layers)if(!strcmp(l.layerName,layer)){ci.enabledLayerCount=1;ci.ppEnabledLayerNames=&layer;ci.enabledExtensionCount=3;}
#endif
 VK(vkCreateInstance(&ci,nullptr,&g.inst));
 if(ci.enabledLayerCount){
 VkDebugUtilsMessengerCreateInfoEXT m{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
 m.messageSeverity=VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT|VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
 m.messageType=7;m.pfnUserCallback=validation;
 auto fn=(PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(g.inst,"vkCreateDebugUtilsMessengerEXT");
 if(fn)VK(fn(g.inst,&m,nullptr,&g.debug));}
 VkWin32SurfaceCreateInfoKHR surfaceInfo{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};surfaceInfo.hwnd=g.hwnd;surfaceInfo.hinstance=GetModuleHandleW(nullptr);
 VK(vkCreateWin32SurfaceKHR(g.inst,&surfaceInfo,nullptr,&g.surface));
 VK(vkEnumeratePhysicalDevices(g.inst,&n,nullptr));std::vector<VkPhysicalDevice> devices(n);VK(vkEnumeratePhysicalDevices(g.inst,&n,devices.data()));
 bool timeSupported=false;
 for(auto d:devices){
 VkPhysicalDeviceProperties props;vkGetPhysicalDeviceProperties(d,&props);
 if(props.apiVersion<VK_API_VERSION_1_3||(g.physical&&props.deviceType!=VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU))continue;
 vkGetPhysicalDeviceQueueFamilyProperties(d,&n,nullptr);std::vector<VkQueueFamilyProperties> queues(n);vkGetPhysicalDeviceQueueFamilyProperties(d,&n,queues.data());
 for(U i=0;i<n;i++){
 VkBool32 yes;VK(vkGetPhysicalDeviceSurfaceSupportKHR(d,i,g.surface,&yes));
 if(yes&&(queues[i].queueFlags&VK_QUEUE_GRAPHICS_BIT)){g.family=i;g.physical=d;g.props=props;timeSupported=queues[i].timestampValidBits!=0;break;}}
 }
 if(!g.physical)throw std::runtime_error("Vulkan 1.3 graphics and presentation queue unavailable");
 g.stats->device=g.props.deviceName;
 float priority=1;
 VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};queue.queueFamilyIndex=g.family;queue.queueCount=1;queue.pQueuePriorities=&priority;
 VkPhysicalDeviceVulkan13Features v13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};v13.dynamicRendering=true;
 VkPhysicalDeviceFeatures enabled{};enabled.samplerAnisotropy=true;
 const char* swap="VK_KHR_swapchain";
 VkDeviceCreateInfo deviceInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};deviceInfo.pNext=&v13;deviceInfo.queueCreateInfoCount=1;deviceInfo.pQueueCreateInfos=&queue;deviceInfo.enabledExtensionCount=1;deviceInfo.ppEnabledExtensionNames=&swap;deviceInfo.pEnabledFeatures=&enabled;
 VK(vkCreateDevice(g.physical,&deviceInfo,nullptr,&g.dev));vkGetDeviceQueue(g.dev,g.family,0,&g.queue);
 VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};pool.queueFamilyIndex=g.family;pool.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
 VK(vkCreateCommandPool(g.dev,&pool,nullptr,&g.pool));
 for(Frame& frame:g.f){
 VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};alloc.commandBufferCount=1;alloc.commandPool=g.pool;
 VK(vkAllocateCommandBuffers(g.dev,&alloc,&frame.cmd));
 VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};fence.flags=VK_FENCE_CREATE_SIGNALED_BIT;
 VK(vkCreateFence(g.dev,&fence,nullptr,&frame.fence));
 VkSemaphoreCreateInfo sem{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};VK(vkCreateSemaphore(g.dev,&sem,nullptr,&frame.acquire));
 frame.dynamic=buffer(24ull<<20,VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
 }
 if(timeSupported){VkQueryPoolCreateInfo query{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};query.queryType=VK_QUERY_TYPE_TIMESTAMP;query.queryCount=frames*2;
 VK(vkCreateQueryPool(g.dev,&query,nullptr,&g.queries));}
}
void drawBatch(Batch b){if(b.count){vkCmdDraw(g.cmd,b.count,1,b.start,0);g.stats->draws++;g.stats->triangles+=b.count/3;}}
void bind(VkPipeline p,Buffer* buffer=nullptr){
 vkCmdBindPipeline(g.cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,p);
 if(buffer){VkDeviceSize offset=0;vkCmdBindVertexBuffers(g.cmd,0,1,&buffer->b,&offset);}
}
void camera(const Camera& c){vkCmdPushConstants(g.cmd,g.layout,VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,0,sizeof(c),&c);}
void target(U w,U h,VkImageView rgb,VkImageView z={},bool keepZ=false,bool keepColor=false){
 VkRenderingAttachmentInfo col{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};col.imageView=rgb;col.imageLayout=color;
 col.loadOp=keepColor?VK_ATTACHMENT_LOAD_OP_LOAD:VK_ATTACHMENT_LOAD_OP_CLEAR;col.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
 auto dep=col;dep.imageView=z;dep.imageLayout=depth;dep.clearValue.depthStencil={0,0};if(keepZ)dep.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;
 VkRenderingInfo s{VK_STRUCTURE_TYPE_RENDERING_INFO};s.renderArea.extent={w,h};s.layerCount=1;
 if(rgb){s.colorAttachmentCount=1;s.pColorAttachments=&col;}
 if(z)s.pDepthAttachment=&dep;
 vkCmdBeginRendering(g.cmd,&s);VkViewport viewport{0,0,float(w),float(h),0,1};
 vkCmdSetViewport(g.cmd,0,1,&viewport);vkCmdSetScissor(g.cmd,0,1,&s.renderArea);
}
void drawWorld(const Camera& c){
 const float kx=sqrtf(1+c.tx*c.tx),ky=sqrtf(1+c.ty*c.ty);
 for(auto& b:g.blocks){
 V delta=b.p-c.eye;float dist=len(delta)-b.r;
 if(c.mode==2.){if(dist>c.radius*2.7f)continue;}
 else{
 float z=dot(delta,c.dir);if(z<-b.r||fabsf(dot(delta,c.right))>z*c.tx+b.r*kx||fabsf(dot(delta,c.up))>z*c.ty+b.r*ky)continue;
 if(c.mode==1.&&dist>7000)continue;
 }
 bool low=c.mode==1.||dist>1750;
 drawBatch(low&&b.farMesh.count?b.farMesh:b.nearMesh);
 }
 for(auto& block:g.clusters){
 if(len(c.eye-block.center)>block.radius+(block.offset==1?2000:700))continue;
 vkCmdDraw(g.cmd,block.batch.count,block.count,block.batch.start,block.offset);
 g.stats->draws++;g.stats->triangles+=block.batch.count/3*block.count;
 }
 if(c.mode!=2.)drawBatch(g.ocean);
}
void probe(Camera c,U face){
 static const V forward[]={X,-X,Y,-Y,Z,-Z},up[]={Y,Y,-Z,Z,Y,Y};
 c.eye=c.focus;c.dir=forward[face];c.up=up[face];c.right=cross(c.up,c.dir);c.tx=c.ty=1;c.mode=1;
 transition(g.cube,undef,color,range(g.cube,0,1,face,1));layout(g.cubeZ,depth);
 target(g.cube.w,g.cube.h,g.faces[face],g.cubeZ.view);
 camera(c);bind(g.probe,&g.world);drawWorld(c);
 bind(g.sky);drawBatch({0,3});vkCmdEndRendering(g.cmd);
 transition(g.cube,color,dst,range(g.cube,0,1,face,1));
 transition(g.cube,undef,dst,range(g.cube,1,g.cube.mips-1,face,1));mips(g.cube,face);
}
void saveImage(const std::wstring& file,U w,U h){
 BITMAPFILEHEADER fh{};fh.bfType=0x4d42;fh.bfOffBits=sizeof(fh)+sizeof(BITMAPINFOHEADER);fh.bfSize=fh.bfOffBits+w*h*4;
 BITMAPINFOHEADER info{};info.biSize=sizeof(info);info.biWidth=w;info.biHeight=-int(h);info.biPlanes=1;info.biBitCount=32;
 FILE* out=_wfopen(file.c_str(),L"wb");if(!out)throw std::runtime_error("Could not save frame");
 auto* pixels=(unsigned char*)g.readback.ptr;if(g.format.format==VK_FORMAT_R8G8B8A8_UNORM)for(U i=0;i<w*h*4;i+=4)std::swap(pixels[i],pixels[i+2]);
 fwrite(&fh,sizeof(fh),1,out);fwrite(&info,sizeof(info),1,out);fwrite(pixels,4,w*h,out);fclose(out);
}
}
void Renderer::init(void* window,const Options& o){
 g.stats=&stats;g.opt=o;g.hwnd=(HWND)window;initDevice();descriptors();
 g.shadowSize=512<<o.shadow;g.cubeSize=64<<o.reflection;
 for(auto& sh:g.shadows)sh=image(g.shadowSize,g.shadowSize,DEPTH);
 g.cube=image(g.cubeSize,g.cubeSize,HDR,6,7+o.reflection);
 g.cubeZ=image(g.cubeSize,g.cubeSize,DEPTH);for(U i=0;i<6;i++)g.faces[i]=view(g.cube,HDR,VK_IMAGE_VIEW_TYPE_2D,i);
 staticData();textureData();g.adapt=image(1,1,HDR);resize();
 g.shadow=pipeline(nullptr,true,true,true,false);
 g.opaque=pipeline("lit.frag",true,true,true,false);g.transparent=pipeline("blended.frag",true,true,false,true);
 g.probe=pipeline("cube.frag",true,true,true,false);
 g.sky=pipeline("sky.frag",false,true,false,false);
 g.cloud=pipeline("cloud.frag",false,false,false,false);
 g.meter=pipeline("meter.frag",false,false,false,true);
 g.post=pipeline("post.frag",false,false,false,false,g.format.format);
 g.hud=pipeline("hud.frag",true,false,false,true,g.format.format);
}
void Renderer::resize(){
 VK(vkDeviceWaitIdle(g.dev));
 VkSurfaceCapabilitiesKHR caps{};VK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(g.physical,g.surface,&caps));
 if(!caps.currentExtent.width||!caps.currentExtent.height){dirty=true;return;}
 dropTargets();
 width=int(caps.currentExtent.width);height=int(caps.currentExtent.height);
 U n=0;VK(vkGetPhysicalDeviceSurfaceFormatsKHR(g.physical,g.surface,&n,nullptr));std::vector<VkSurfaceFormatKHR> formats(n);VK(vkGetPhysicalDeviceSurfaceFormatsKHR(g.physical,g.surface,&n,formats.data()));
 for(auto a:formats)if(a.format==VK_FORMAT_B8G8R8A8_UNORM||a.format==VK_FORMAT_R8G8B8A8_UNORM){g.format=a;break;}
 if(!g.format.format)throw std::runtime_error("No supported 8-bit swapchain format");
 VK(vkGetPhysicalDeviceSurfacePresentModesKHR(g.physical,g.surface,&n,nullptr));std::vector<VkPresentModeKHR> modes(n);VK(vkGetPhysicalDeviceSurfacePresentModesKHR(g.physical,g.surface,&n,modes.data()));
 VkPresentModeKHR mode=VK_PRESENT_MODE_FIFO_KHR;stats.present="FIFO";
 if(g.opt.uncapped){
 if(std::find(modes.begin(),modes.end(),VK_PRESENT_MODE_IMMEDIATE_KHR)!=modes.end()){mode=VK_PRESENT_MODE_IMMEDIATE_KHR;stats.present="IMMEDIATE";}
 else if(std::find(modes.begin(),modes.end(),VK_PRESENT_MODE_MAILBOX_KHR)!=modes.end()){mode=VK_PRESENT_MODE_MAILBOX_KHR;stats.present="MAILBOX";}}
 VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};ci.surface=g.surface;
 ci.minImageCount=std::max(3u,caps.minImageCount);if(caps.maxImageCount)ci.minImageCount=std::min(ci.minImageCount,caps.maxImageCount);
 ci.imageFormat=g.format.format;ci.imageColorSpace=g.format.colorSpace;ci.imageExtent=caps.currentExtent;ci.imageArrayLayers=1;
 ci.imageUsage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;ci.preTransform=caps.currentTransform;ci.compositeAlpha=VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;ci.presentMode=mode;ci.clipped=true;
 VK(vkCreateSwapchainKHR(g.dev,&ci,nullptr,&g.swap));VK(vkGetSwapchainImagesKHR(g.dev,g.swap,&n,nullptr));std::vector<VkImage> back(n);VK(vkGetSwapchainImagesKHR(g.dev,g.swap,&n,back.data()));
 g.back.resize(n);g.present.resize(n);
 for(U i=0;i<n;i++){
 g.back[i].im=back[i];g.back[i].view=view(g.back[i],g.format.format);
 VkSemaphoreCreateInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};VK(vkCreateSemaphore(g.dev,&info,nullptr,&g.present[i]));}
 g.hdr=image(width,height,HDR);g.overlay=image(width,height,HDR);g.z=image(width,height,DEPTH);int div=4-g.opt.cloud;
 g.clouds=image((width+div-1)/div,(height+div-1)/div,HDR);
 connect();dirty=false;
 printf("%s | %d x %d | %s\n",stats.device.c_str(),width,height,stats.present.c_str());fflush(stdout);
}
bool Renderer::draw(Camera cam,const Mesh& dynamic,const Mesh& hud,const std::wstring& save){
 if(dirty)return false;
 auto& f=g.f[g.index];
 VK(vkWaitForFences(g.dev,1,&f.fence,true,UINT64_MAX));
 U id=0;VkResult result=vkAcquireNextImageKHR(g.dev,g.swap,UINT64_MAX,f.acquire,{},&id);
 if(result==VK_ERROR_OUT_OF_DATE_KHR){dirty=true;return false;}
 if(result==VK_SUBOPTIMAL_KHR)dirty=true;else VK(result);
 if(f.stamp){uint64_t t[2]{};
 if(vkGetQueryPoolResults(g.dev,g.queries,g.index*2,2,sizeof(t),t,8,VK_QUERY_RESULT_64_BIT)==VK_SUCCESS)stats.gpu=float(t[1]-t[0])*g.props.limits.timestampPeriod*.000001f;}
 stats.draws=stats.triangles=0;
 VK(vkResetFences(g.dev,1,&f.fence));
 size_t bytes=(dynamic.v.size()+dynamic.trans.size()+hud.v.size())*sizeof(Vertex);
 if(bytes>f.dynamic.size){release(f.dynamic);f.dynamic=buffer(bytes*2,VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);}
 U offset=0;
 auto fill=[&](const std::vector<Vertex>& v){
 Batch b{offset,U(v.size())};if(b.count)memcpy((Vertex*)f.dynamic.ptr+offset,v.data(),b.count*sizeof(Vertex));offset+=b.count;return b;
 };
 auto solids=fill(dynamic.v),glass=fill(dynamic.trans),ui=fill(hud.v);
 begin(f.cmd);
 if(g.queries){
 vkCmdResetQueryPool(g.cmd,g.queries,g.index*2,2);
 vkCmdWriteTimestamp(g.cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,g.queries,g.index*2);f.stamp=true;}
 vkCmdBindDescriptorSets(g.cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,g.layout,0,1,&g.set,0,nullptr);
 VkDeviceSize zero=0;vkCmdBindVertexBuffers(g.cmd,1,1,&g.translations.b,&zero);
 cam.quality=float(g.shadowSize);cam.radius=float(g.opt.cloud);
 bool initialize=refresh;
 if(refresh){for(U i=0;i<6;i++)probe(cam,i);refresh=false;}
 else{probe(cam,g.face);g.face=(g.face+1)%6;}
 for(int i=0;i<2;i++){
 Image& sh=g.shadows[i];layout(sh,depth);target(sh.w,sh.h,{},sh.view);
 Camera s=cam;s.eye=s.focus;s.mode=2;s.radius=i?470.f:28.f;
 camera(s);bind(g.shadow,&g.world);drawWorld(s);
 bind(g.shadow,&f.dynamic);drawBatch(solids);vkCmdEndRendering(g.cmd);layout(sh,sampled);}
 layout(g.hdr,color);layout(g.z,depth);target(width,height,g.hdr.view,g.z.view);
 camera(cam);bind(g.opaque,&f.dynamic);drawBatch(solids);
 bind(g.opaque,&g.world);drawWorld(cam);
 bind(g.sky);drawBatch({0,3});
 vkCmdEndRendering(g.cmd);
 layout(g.hdr,sampled);layout(g.z,sampled);layout(g.clouds,color);
 target(g.clouds.w,g.clouds.h,g.clouds.view);bind(g.cloud);drawBatch({0,3});vkCmdEndRendering(g.cmd);layout(g.clouds,sampled);
 layout(g.z,depth);layout(g.overlay,color);
 target(width,height,g.overlay.view,g.z.view,true);
 bind(g.transparent,&f.dynamic);drawBatch(glass);vkCmdEndRendering(g.cmd);
 layout(g.z,sampled);layout(g.overlay,sampled);
 layout(g.adapt,color);
 target(1,1,g.adapt.view,{},false,!initialize);
 if(initialize){cam.light.x=1;camera(cam);}
 bind(g.meter);drawBatch({0,3});vkCmdEndRendering(g.cmd);layout(g.adapt,sampled);
 auto& back=g.back[id];layout(back,color);target(width,height,back.view);
 bind(g.post);drawBatch({0,3});
 cam.mode=8;camera(cam);bind(g.hud,&f.dynamic);drawBatch(ui);vkCmdEndRendering(g.cmd);
 if(!save.empty()){
 layout(back,src);if(!g.readback.b)g.readback=buffer(VkDeviceSize(width)*height*4,VK_BUFFER_USAGE_TRANSFER_DST_BIT);
 VkBufferImageCopy copy{};copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};copy.imageExtent={U(width),U(height),1};
 vkCmdCopyImageToBuffer(g.cmd,back.im,src,g.readback.b,1,&copy);}
 layout(back,VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
 if(g.queries)vkCmdWriteTimestamp(g.cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,g.queries,g.index*2+1);
 VK(vkEndCommandBuffer(g.cmd));VkPipelineStageFlags stage=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
 VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};submit.commandBufferCount=1;submit.pCommandBuffers=&g.cmd;submit.waitSemaphoreCount=1;submit.pWaitSemaphores=&f.acquire;submit.pWaitDstStageMask=&stage;submit.signalSemaphoreCount=1;submit.pSignalSemaphores=&g.present[id];
 VK(vkQueueSubmit(g.queue,1,&submit,f.fence));
 VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};info.swapchainCount=1;info.pSwapchains=&g.swap;info.pImageIndices=&id;info.waitSemaphoreCount=1;info.pWaitSemaphores=&g.present[id];
 result=vkQueuePresentKHR(g.queue,&info);
 if(result==VK_ERROR_OUT_OF_DATE_KHR||result==VK_SUBOPTIMAL_KHR)dirty=true;else VK(result);
 if(!save.empty()){VK(vkWaitForFences(g.dev,1,&f.fence,true,UINT64_MAX));saveImage(save,width,height);}
 g.index=(g.index+1)%frames;return true;
}
void Renderer::shutdown(){
 vkDeviceWaitIdle(g.dev);dropTargets();
 for(auto p:{g.shadow,g.opaque,g.transparent,g.probe,g.sky,g.cloud,g.meter,g.post,g.hud})vkDestroyPipeline(g.dev,p,nullptr);
 for(auto v:g.faces)vkDestroyImageView(g.dev,v,nullptr);
 for(Image* a:{&g.adapt,&g.cube,&g.cubeZ,&g.shadows[0],&g.shadows[1],&g.maps,&g.noise})release(*a);
 release(g.world);release(g.translations);
 for(auto& f:g.f){release(f.dynamic);vkDestroyFence(g.dev,f.fence,nullptr);vkDestroySemaphore(g.dev,f.acquire,nullptr);}
 vkDestroyQueryPool(g.dev,g.queries,nullptr);vkDestroyCommandPool(g.dev,g.pool,nullptr);
 vkDestroyDescriptorPool(g.dev,g.descPool,nullptr);vkDestroyPipelineLayout(g.dev,g.layout,nullptr);vkDestroyDescriptorSetLayout(g.dev,g.schema,nullptr);
 for(auto s:{g.linear,g.compare,g.nearest,g.repeat})vkDestroySampler(g.dev,s,nullptr);
 vkDestroyDevice(g.dev,nullptr);vkDestroySurfaceKHR(g.inst,g.surface,nullptr);
 if(g.debug){auto fn=(PFN_vkDestroyDebugUtilsMessengerEXT)vkGetInstanceProcAddr(g.inst,"vkDestroyDebugUtilsMessengerEXT");fn(g.inst,g.debug,nullptr);}
 vkDestroyInstance(g.inst,nullptr);
 if(g.debug)printf("Validation errors: %d\n",stats.errors);
}

