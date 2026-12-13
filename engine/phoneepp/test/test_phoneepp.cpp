#include "phoneepp.h"
#include <cstdio>
#include <cstdint>
#include <cmath>
#include <vector>
#include <cstring>

static float hash2(int x, int y, int seed) {
  unsigned h = unsigned(x*374761393 + y*668265263 + seed*1442695040u);
  h = (h ^ (h >> 13)) * 1274126177u;
  return float((h ^ (h >> 16)) & 1023) / 1023.f;
}
static float noise2d(float fx, float fy, int seed) {
  int x = int(std::floor(fx)), y = int(std::floor(fy));
  float tx = fx - x, ty = fy - y;
  float a = hash2(x,y,seed), b = hash2(x+1,y,seed);
  float c = hash2(x,y+1,seed), d = hash2(x+1,y+1,seed);
  float sx = tx*tx*(3-2*tx), sy = ty*ty*(3-2*ty);
  return (a*(1-sx)+b*sx)*(1-sy) + (c*(1-sx)+d*sx)*sy;
}

static void render(std::vector<uint8_t>& p, int w, int h, int dx, int dy, int seed) {
  p.assign(size_t(w)*h*4, 0);
  unsigned s = seed*2654435761u;
  for (int y=0;y<h;y++) for (int x=0;x<w;x++) {
    int sx=x-dx, sy=y-dy;
    float v = 30.f;
    if (sx>=0&&sy>=0&&sx<w&&sy<h) {
      float gx = 20.f + 200.f*sx/float(w-1);
      float gy = 20.f + 200.f*sy/float(h-1);
      float tex = 60.f*(noise2d(sx/45.f, sy/38.f, 11) - 0.5f);
      v = 0.5f*gx + 0.5f*gy + tex;
    }
    s = s*1664525u + 1013904223u;
    int noise = int((s>>24)&0xFF)/16 - 8;
    uint8_t b=(uint8_t)std::max(0.f,std::min(255.f, v*0.95f+noise));
    uint8_t g=(uint8_t)std::max(0.f,std::min(255.f, v+noise));
    uint8_t r=(uint8_t)std::max(0.f,std::min(255.f, v*1.05f+noise));
    uint8_t* q=&p[(size_t(y)*w+x)*4]; q[0]=b;q[1]=g;q[2]=r;q[3]=255;
  }
}
int main(){
  const int w=640,h=480;
  std::vector<uint8_t> f[3];
  render(f[0],w,h,0,0,1);
  render(f[1],w,h,7,-5,2);
  render(f[2],w,h,-9,4,3);
  phoneepp::Image img[3];
  for(int i=0;i<3;i++){ img[i]={f[i].data(),w,h,w*4}; }
  int dx=0,dy=0;
  bool ok = phoneepp::align(img[0],img[1],32,&dx,&dy);
  printf("align ok=%d dx=%d dy=%d (want 7,-5)\n",ok,dx,dy);
  int dx2=0,dy2=0;
  phoneepp::align(img[0],img[2],32,&dx2,&dy2);
  printf("align2 dx=%d dy=%d (want -9,4)\n",dx2,dy2);
  std::vector<uint8_t> out(size_t(w)*h*4);
  phoneepp::Params params; params.strength=60; params.maxShift=32;
  phoneepp::Report rep;
  bool m = phoneepp::merge(img,3,out.data(),w*4,params,&rep);
  printf("merge ok=%d frames=%d dx=%d dy=%d noise=%.1f mergeMs=%d\n",m,rep.frames,rep.dx,rep.dy,rep.noise,rep.mergeMs);
  phoneepp::Report fr = phoneepp::finish(out.data(),w,h,w*4,params);
  printf("finish skin=%d/1000 ms=%d\n",fr.skinPermille,fr.finishMs);
  double sr=0,sg=0,sb=0; for(size_t i=0;i<size_t(w)*h;i++){sr+=out[i*4];sg+=out[i*4+1];sb+=out[i*4+2];}
  printf("mean b=%.1f g=%.1f r=%.1f\n",sb/(w*h),sg/(w*h),sr/(w*h));
  return 0;
}
