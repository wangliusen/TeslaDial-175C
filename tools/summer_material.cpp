// Summer dial, browser prototype. Camera convention and lighting lookup follow TeslaDial's Halo.
#include <a3d/a3d_binner.h>
#include <backends/soft/a3d_soft_backend.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#define API(name)
namespace {
#ifndef SUMMER_SIZE
#define SUMMER_SIZE 466
#endif
constexpr int W=SUMMER_SIZE, tile=40, N=160;
constexpr float pi=3.14159265359f, R=394.f, f=1290.f;
// Radius, depth, ambient light, grazing reflection, emission, specular response.
// A raised lip, a rounded shoulder, a recessed light guide and the black bowl.
struct Ring { float r,z,grey,sky,fire,spec; };
constexpr Ring profile[]={
 {394,-58,12,6,.06,.16}, {394,-39,61,33,.17,.43}, {393.8f,-12,31,27,.28,.31},
 {393,0,129,39,.87,.82}, {391.5f,1,183,45,1,1}, {390,1.8f,66,35,.98,.71},
 {387,2,37,47,.965,.62}, {382,1,28,48,.92,.58}, {375,-1,21,45,.85,.5},
 {365,-7,16,41,.77,.41}, {350,-17,10,32,.61,.29}, {330,-28,4,17,.45,.13},
 {306,-39,2,5,.30,.05}, {279,-48,1,1,.18,.025}, {240,-54,0,0,.085,0},
 {192,-58,0,0,.03,0}, {126,-60,0,0,0,0}
};
constexpr int rows=sizeof(profile)/sizeof(Ring), V=N*rows+1, T=N*(2*rows-1);
uint32_t rgba[W*W], lut[65536];
uint16_t codes[65536], depth[W*tile], buffer[W*tile], source[3*T], indices[3*T];
float xyz[3*V], uv[2*V], matrix[16], dx[N],dy[N];
a3d::TileBinner bins;
a3d::SoftBackend backend;
a3d::TextureHandle texture;
float clip(float a){return std::clamp(a,0.f,1.f);}
float smooth(float a){a=clip(a);return a*a*(3-2*a);}
float sq(float x){return x*x;}
float shine(float x,float width){return 1.f/sq(1.f+sq(x/width));}
void camera(float yaw,float pitch) {
  float sy=sinf(yaw),cy=cosf(yaw),sp=sinf(pitch),cp=cosf(pitch),nz=cy*cp;
  float fit=sqrtf(1-sq(R/f)*(1-nz*nz));
  float pan=R*R*nz/(f*fit);
  auto col=[&](int i,float x,float y,float w){
    matrix[i]=1.5f*(fit*x+(400.f/W-pan*sy)*w)/400;
    matrix[i+1]=1.5f*(fit*y+(400.f/W-pan*cy*sp)*w)/400;
    matrix[i+3]=1.5f*w;
  };
  col(0,cy,-sy*sp,-sy*cp/f);
  col(4,0,cp,-sp/f);
  col(8,-sy,-cy*sp,-nz/f);
  col(12,0,0,1);
}
}
API(setup) int setup(){
  if(!bins.configure(W,W,W,tile,T,V)) return 0;
  bins.setCulling(1);
  for(int i=0;i<65536;i++)codes[i]=i;
  texture=backend.createTexture(256,256,0,codes);
  if(!texture.valid())return 0;
  backend.setCulling(1);
  backend.setViewportSize(W,W);
  backend.setZBuffer(depth);
  backend.setShading(a3d::Shading::Unlit,a3d::TextureMode::Perspective);
  int used=0;
  auto tri=[&](int a,int b,int c){source[used++]=a;source[used++]=b;source[used++]=c;};
  for(int i=0;i<N;i++){
    dx[i]=sinf(i*2*pi/N);dy[i]=-cosf(i*2*pi/N);
    for(int j=0;j<rows;j++){
      int a=j*N+i,b=j*N+(i+1)%N;
      xyz[3*a]=profile[j].r*dx[i];xyz[3*a+1]=profile[j].r*dy[i];xyz[3*a+2]=profile[j].z;
      if(j+1<rows){tri(a,b,a+N);tri(b,b+N,a+N);}
      else tri(a,b,V-1);
    }
  }
  xyz[3*(V-1)+2]=-62;
  uv[2*(V-1)]=uv[2*(V-1)+1]=.5f/256;
  return used/3;
}
API(palette) uint32_t *palette(){return lut;}
API(projection) float *projection(){return matrix;}
API(draw) uint32_t *draw(float yaw,float pitch,float power,float sweep,float relief){
  camera(yaw,pitch);
  static float previous=1.f;
  if(previous!=relief){
    for(int j=0;j<rows;j++)
      for(int i=0;i<N;i++)xyz[3*(j*N+i)+2]=profile[j].z*relief;
    xyz[3*(V-1)+2]=-62*relief;
    previous=relief;
  }
  for(int i=0;i<N;i++){
    float x=dx[i],y=dy[i],a=(i<N/2?i:i-N)*2*pi/N;
    float sky=smooth((-y+.16f+pitch*.52f+x*yaw*.72f)/1.15f);
    float south=smooth((y+.25f-x*yaw*.52f+pitch*.18f)/1.05f);
    float key=shine(a+.95f-yaw*1.3f-sweep*.25f,.19f);
    float edge=shine(a-1.13f-yaw*1.55f-pitch*.5f,.31f);
    float flash=shine(x+.86f*yaw+.24f*sweep,.5f);
    for(int j=0;j<rows;j++){
      const Ring& ring=profile[j];
      float energy=ring.fire*south;
      energy+=power*energy*(1-energy)*.66f+flash*energy*(1-energy)*.29f;
      float grey=ring.grey+ring.sky*sky+ring.spec*(87*key+54*edge+9*flash);
      grey*=1-.71f*south;
      uv[2*(j*N+i)]=(.5f+std::min(grey,255.f))/256;
      uv[2*(j*N+i)+1]=(.5f+255*clip(energy))/256;
    }
  }
  if(!bins.bin(xyz,V,source,T,matrix))return nullptr;
  a3d::ProjectedBatch batch{};
  batch.indices=indices; batch.screenX=bins.screenX(); batch.screenY=bins.screenY();
  batch.screenW=bins.screenW(); batch.behind=bins.behind(); batch.texcoords=uv;
  batch.indTexcoords=indices; batch.texture=texture;
  for(int t=0;t<bins.tileCount();t++){
    int x,y,w,h;
    bins.tileRect(t,x,y,w,h);
    int n=bins.buildTileIndices(t,source,indices,T);
    if(n<0)return nullptr;
    std::memset(buffer,0,w*h*sizeof(uint16_t));
    if(n){
      batch.nbTriangles=n;
      backend.setTarget(buffer,w,h,w);backend.setOffset(x,y);
      backend.clearZBuffer();backend.drawTrianglesProjected(batch);
    }
    uint32_t *out=rgba+W*y;
    for(int k=0;k<w*h;k++)out[k]=lut[buffer[k]];
  }
  return rgba;
}

// Bake the front camera's two lighting coordinates. The device still
// chooses the material color and projects the dial at runtime.
// c++ -O2 -std=c++17 -isystem third_party/a3d/src tools/summer_material.cpp -o /tmp/td-bake
// /tmp/td-bake > main/summer_material.inc
#include <cstdio>
int main() {
    if(!setup()) return 1;
    for(int i=0;i<65536;i++) {
        unsigned sky=i&255, glow=i>>8;
        // Reserve indices 0..63 for the neutral bezel, 64..255 for
        // the light guide. Combine soft sky and emission near the lip.
        lut[i]=glow < 28 || (sky>glow && glow<118) ?
            std::min(63u,(sky+2)/4) : 64+std::min(191u,(glow+sky/5)*191/255);
    }
    if(!draw(0,0,0,0,1))return 2;
    std::puts("// Generated from the A3D mesh by tools/summer_material.cpp");
    for(int y=0;y<W;y++){
        for(int x=0;x<W;x++)std::printf("%u,",rgba[y*W+x]);
        std::puts("");
    }
}
