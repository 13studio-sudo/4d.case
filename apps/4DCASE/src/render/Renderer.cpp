#include <unordered_map>
#include <unordered_set>
#include "render/Renderer.h"
#include "kernel/Mesher.h"
#include "io/SceneIO.h"
#include "kernel/Document.h"
#include "core/Log.h"
#include "core/Settings.h"
#include <glad/glad.h>
#include "stb_image.h"
#include <cstring>
#include <cmath>
#include <functional>
#include <algorithm>
#include <array>
#include <cstdint>

namespace c4d {

// ================================================================ shaders
static const char* kMeshVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec3 aNrm; layout(location=2) in float aFace;
uniform mat4 uMVP; uniform mat4 uView; uniform mat4 uModel; uniform vec4 uClip; uniform int uClipOn;
out vec3 vN; out vec3 vNW; out vec3 vPosV; flat out int vFace;
void main(){ gl_Position=uMVP*vec4(aPos,1.0); vN=mat3(uView)*aNrm; vNW=mat3(uModel)*aNrm; vPosV=(uView*vec4(aPos,1.0)).xyz; vFace=int(aFace+0.5);
 gl_ClipDistance[0]= uClipOn==1 ? dot(vec4(aPos,1.0),uClip) : 1.0; })";

static const char* kMeshFS = R"(#version 330 core
in vec3 vN; in vec3 vNW; in vec3 vPosV; flat in int vFace;
uniform vec4 uColor; uniform vec4 uHover; uniform vec4 uSel; uniform usamplerBuffer uState; uniform int uUseState; uniform int uBodyState;
uniform int uPick; uniform uint uIdBase; uniform int uMode; uniform vec3 uPull;
out vec4 frag;
vec3 idc(uint id){ return vec3(float(id&255u),float((id>>8)&255u),float((id>>16)&255u))/255.0; }
// soft studio: bright top, dark floor, a soft horizon band and two softbox stripes (view space)
vec3 studio(vec3 r){ float t=r.y;
 vec3 e= t>0.0 ? mix(vec3(0.27),vec3(0.80),smoothstep(0.0,0.8,t)) : mix(vec3(0.27),vec3(0.06),smoothstep(0.0,0.45,-t));   // no step at the horizon: a wide flank that passes the vertical would show it as a crack
 e*=1.0-0.30*exp(-(t*t)/0.012);
 e+=vec3(0.30)*exp(-pow((r.x-0.42)/0.10,2.0))*smoothstep(-0.05,0.35,t)+vec3(0.18)*exp(-pow((r.x+0.55)/0.07,2.0))*smoothstep(-0.05,0.35,t);
 return e; }
void main(){
 if(uPick==1){ frag=vec4(idc(uIdBase+uint(max(vFace,1))-1u),1.0); return; }
 vec3 n=normalize(vN); if(!gl_FrontFacing) n=-n;
 vec3 nw=normalize(vNW); if(!gl_FrontFacing) nw=-nw;
 vec3 v=normalize(-vPosV);
 vec3 L1=normalize(vec3(0.35,0.55,1.0)), L2=normalize(vec3(-0.7,-0.3,0.35));
 float d=max(dot(n,L1),0.0)*0.62+max(dot(n,L2),0.0)*0.22+0.24;
 float sp=pow(max(dot(n,normalize(L1+v)),0.0),48.0)*0.22;
 vec3 col=uColor.rgb*d+vec3(sp);
 if(uMode==1){ vec3 r=reflect(-v,n); float s=sin((r.y+r.x*0.15)*36.0); col= s>0.0? vec3(0.96):vec3(0.07); }
 else if(uMode==5){ vec3 env=studio(reflect(-v,n));
   float lum=dot(uColor.rgb,vec3(0.3,0.59,0.11)); float k=mix(0.16,0.85,smoothstep(0.06,0.45,lum));
   col=uColor.rgb*d*(1.0-0.8*k)+env*mix(vec3(1.0),uColor.rgb/max(lum,0.05),0.25)*k;
   col=vec3(1.0)-exp(-col*1.25); }   // filmic roll-off: highlights never clip to flat white
 else if(uMode==2){ float k=length(fwidth(n))/max(length(fwidth(vPosV)),1e-6); float t=clamp(log(1.0+k*60.0)/3.2,0.0,1.0);
   vec3 c=t<0.5? mix(vec3(0.15,0.35,1.0),vec3(0.2,0.9,0.3),t*2.0) : mix(vec3(0.2,0.9,0.3),vec3(1.0,0.2,0.1),(t-0.5)*2.0); col=c*(0.55+0.45*d); }
 else if(uMode==3){ float a=degrees(asin(clamp(dot(nw,normalize(uPull)),-1.0,1.0)));
   vec3 c= a>1.0? vec3(0.25,0.8,0.3) : (a<-1.0? vec3(0.9,0.25,0.2) : vec3(0.95,0.85,0.2)); col=c*(0.55+0.45*d); }
 float alpha=uColor.a;
 if(alpha<0.999 && (uMode==0 || uMode==5)){      // glass, lenses: see-through face-on, a mirror at grazing angles (Schlick)
   float c=clamp(abs(dot(n,v)),0.0,1.0); float F=0.04+0.96*pow(1.0-c,5.0);
   vec3 env=studio(reflect(-v,n));
   col=mix(uColor.rgb*(0.35+0.4*d), env, 0.25+0.75*F) + vec3(pow(max(dot(n,normalize(L1+v)),0.0),180.0)*0.9);
   if(uMode==5) col=vec3(1.0)-exp(-col*1.25);
   alpha=clamp(alpha+(1.0-alpha)*F, 0.0, 1.0); }
 uint st= uUseState==1 ? texelFetch(uState,vFace).r : 0u; st|=uint(uBodyState);
 if((st&2u)!=0u) col=mix(col,uSel.rgb,0.55);
 else if((st&1u)!=0u) col=mix(col,uHover.rgb,0.45);
 frag=vec4(col,alpha);
})";

static const char* kLineVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in float aEdge;
uniform mat4 uMVP; uniform vec4 uClip; uniform int uClipOn;
flat out int gEdge; out float gClip; out vec4 gCol; out float gId;
void main(){ gl_Position=uMVP*vec4(aPos,1.0); gEdge=int(aEdge+0.5); gCol=vec4(0.0); gId=0.0; gClip= uClipOn==1 ? dot(vec4(aPos,1.0),uClip) : 1.0; })";

static const char* kGS = R"(#version 330 core
layout(lines) in; layout(triangle_strip, max_vertices=4) out;
uniform vec2 uViewport; uniform float uWidth;
flat in int gEdge[]; in float gClip[]; in vec4 gCol[]; in float gId[];
flat out int fEdge; out vec4 fCol; flat out float fId; out float fT; noperspective out vec3 fC;   // fC: the line's own centre, window x y depth
void emit(vec4 p, vec2 o, float c, float t, int i){ gl_Position=p+vec4(o*p.w,0.0,0.0); gl_ClipDistance[0]=c; fEdge=gEdge[0]; fCol=gCol[i]; fId=gId[0]; fT=t; fC=vec3((p.xy/p.w*0.5+0.5)*uViewport,p.z/p.w*0.5+0.5); EmitVertex(); }
void main(){
 vec4 p0=gl_in[0].gl_Position, p1=gl_in[1].gl_Position;
 if(p0.w<1e-6 && p1.w<1e-6) return;
 if(p0.w<1e-6){ float t=(1e-6-p0.w)/(p1.w-p0.w); p0=mix(p0,p1,t); }
 if(p1.w<1e-6){ float t=(1e-6-p1.w)/(p0.w-p1.w); p1=mix(p1,p0,t); }
 vec2 h=uViewport*0.5; vec2 s0=p0.xy/p0.w*h, s1=p1.xy/p1.w*h; vec2 d=s1-s0; float L=length(d);
 d= L>1e-6 ? d/L : vec2(1.0,0.0);
 vec2 n=vec2(-d.y,d.x)*uWidth*0.5/h; vec2 e=d*uWidth*0.5/h;
 emit(p0,n-e,gClip[0],0.0,0); emit(p0,-n-e,gClip[0],0.0,0); emit(p1,n+e,gClip[1],L,1); emit(p1,-n+e,gClip[1],L,1);
 EndPrimitive(); })";

static const char* kLineFS = R"(#version 330 core
flat in int fEdge; in vec4 fCol; flat in float fId; in float fT; noperspective in vec3 fC;
uniform sampler2D uDepth; uniform int uHid;
// Hidden edges: the polygon offset that keeps edges clear of their own faces grows with the slope of the face, so an edge a few mm
// behind a thin or steep face came through as dashes. The centre of the line is compared with the exact (not offset) surface there:
// the depth is extended from the nearest pixel with the one-sided slopes, the farthest of the four guesses counts.
bool hidden(){ ivec2 b=ivec2(floor(fC.xy)), m=textureSize(uDepth,0)-1; if(any(lessThan(b,ivec2(1)))||any(greaterThanEqual(b,m))) return false;
 float d=texelFetch(uDepth,b,0).r; vec2 f=fC.xy-(vec2(b)+0.5);
 vec2 p=vec2(texelFetch(uDepth,b+ivec2(1,0),0).r,texelFetch(uDepth,b+ivec2(0,1),0).r)-d, q=d-vec2(texelFetch(uDepth,b-ivec2(1,0),0).r,texelFetch(uDepth,b-ivec2(0,1),0).r);
 vec2 g=min(abs(p),abs(q)); vec2 e=max(p*f,q*f); return fC.z > d+e.x+e.y+0.25*(g.x+g.y)+5e-7; }
uniform vec4 uColor; uniform vec4 uHover; uniform vec4 uSel; uniform usamplerBuffer uState; uniform int uUseState; uniform int uBodyState;
uniform int uPick; uniform uint uIdBase; uniform int uDyn; uniform float uDash;
out vec4 frag;
vec3 idc(uint id){ return vec3(float(id&255u),float((id>>8)&255u),float((id>>16)&255u))/255.0; }
void main(){
 if(uDash>0.0 && mod(fT,uDash*2.0)>uDash) discard;
 if(uDyn==1){
   if(uPick==1){ if(fId<0.5) discard; uint id=uint(fId+0.5); frag=vec4(idc(id),1.0); return; }
   frag=fCol; return; }
 if(uPick==1){ frag=vec4(idc(uIdBase+uint(max(fEdge,1))-1u),1.0); return; }
 uint st= uUseState==1 ? texelFetch(uState,fEdge).r : 0u; st|=uint(uBodyState);
 vec4 c=uColor; if((st&2u)!=0u) c=uSel; else if((st&1u)!=0u) c=uHover;
 if(uHid==1 && hidden()) discard;
 frag=c; })";

static const char* kDLineVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec4 aCol; layout(location=2) in float aId;
uniform mat4 uMVP; uniform vec4 uClip; uniform int uClipOn; uniform float uPointSize;
flat out int gEdge; out float gClip; out vec4 gCol; out float gId;
void main(){ gl_Position=uMVP*vec4(aPos,1.0); gEdge=0; gCol=aCol; gId=aId; gClip= uClipOn==1 ? dot(vec4(aPos,1.0),uClip) : 1.0; gl_PointSize=uPointSize; })";

static const char* kPointVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec4 aCol; layout(location=2) in float aId;
uniform mat4 uMVP; uniform float uPointSize;
out vec4 vCol; flat out float vId;
void main(){ gl_Position=uMVP*vec4(aPos,1.0); gl_Position.z-=0.0004*gl_Position.w; vCol=aCol; vId=aId; gl_PointSize=uPointSize; })";

static const char* kPointFS = R"(#version 330 core
in vec4 vCol; flat in float vId; uniform int uPick; out vec4 frag;
vec3 idc(uint id){ return vec3(float(id&255u),float((id>>8)&255u),float((id>>16)&255u))/255.0; }
void main(){ vec2 c=gl_PointCoord-vec2(0.5); if(dot(c,c)>0.25) discard;
 if(uPick==1){ if(vId<0.5) discard; frag=vec4(idc(uint(vId+0.5)),1.0); return; }
 frag=vCol; })";

static const char* kTriVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec4 aCol; layout(location=2) in float aId;
uniform mat4 uMVP; uniform vec4 uClip; uniform int uClipOn;
out vec4 vCol; flat out float vId;
void main(){ gl_Position=uMVP*vec4(aPos,1.0); vCol=aCol; vId=aId; gl_ClipDistance[0]= uClipOn==1 ? dot(vec4(aPos,1.0),uClip) : 1.0; })";
static const char* kTriFS = R"(#version 330 core
in vec4 vCol; flat in float vId; uniform int uPick; out vec4 frag;
vec3 idc(uint id){ return vec3(float(id&255u),float((id>>8)&255u),float((id>>16)&255u))/255.0; }
void main(){ if(uPick==1){ if(vId<0.5) discard; frag=vec4(idc(uint(vId+0.5)),1.0); return; } frag=vCol; })";

static const char* kBgVS = R"(#version 330 core
out vec2 uv; void main(){ vec2 p=vec2((gl_VertexID<<1)&2, gl_VertexID&2); uv=p; gl_Position=vec4(p*2.0-1.0,0.999,1.0); })";
static const char* kBgFS = R"(#version 330 core
in vec2 uv; uniform vec4 uTop; uniform vec4 uBottom; out vec4 frag; void main(){ frag=mix(uBottom,uTop,clamp(uv.y,0.0,1.0)); })";

// cut faces of solids: the plane is painted where the stencil says "inside", with a fine 45 degree hatch
static const char* kCapFS = R"(#version 330 core
in vec2 uv; uniform mat4 uInv; uniform mat4 uMVP; uniform vec4 uPlane; uniform vec4 uColor; uniform float uPitch; uniform float uDir; uniform int uStyle; uniform vec3 uLo; uniform vec3 uHi; out vec4 frag;
void main(){ vec2 q=uv*2.0-1.0; vec4 a=uInv*vec4(q,-1.0,1.0), b=uInv*vec4(q,1.0,1.0); vec3 A=a.xyz/a.w, B=b.xyz/b.w; vec3 d=B-A; float nd=dot(uPlane.xyz,d); if(abs(nd)<1e-9) discard;
 float t=-(dot(uPlane.xyz,A)+uPlane.w)/nd; if(t<0.0||t>1.0) discard; vec3 X=A+d*t; if(any(lessThan(X,uLo))||any(greaterThan(X,uHi))) discard; vec4 c=uMVP*vec4(X,1.0); gl_FragDepth=c.z/c.w*0.5+0.5;
 if(uStyle==0){ frag=vec4(uColor.rgb,1.0); return; }
 vec3 n=abs(uPlane.xyz); float h= n.x>n.y&&n.x>n.z ? X.y+uDir*X.z : (n.y>n.z ? X.x+uDir*X.z : X.x+uDir*X.y); float w=fwidth(h), p=uPitch; float f=abs(fract(h/p)-0.5)*p; float l=1.0-smoothstep(0.05*p,0.05*p+w*1.2,f);
 if(uStyle==1){ float lum=dot(uColor.rgb,vec3(0.2126,0.7152,0.0722)); vec3 k= lum>0.40 ? uColor.rgb*0.38 : mix(uColor.rgb,vec3(0.94,0.90,0.84),0.55); frag=vec4(mix(uColor.rgb,k,l*(lum>0.40?0.62:0.70)),1.0); return; }
 frag=vec4(mix(uColor.rgb,uColor.rgb*0.28,l*0.75),1.0); })";

static const char* kTexVS = R"(#version 330 core
layout(location=0) in vec3 aPos; layout(location=1) in vec2 aUV; uniform mat4 uMVP; out vec2 uv;
void main(){ gl_Position=uMVP*vec4(aPos,1.0); uv=aUV; })";
static const char* kTexFS = R"(#version 330 core
in vec2 uv; uniform sampler2D uTex; uniform float uAlpha; uniform int uPick; uniform uint uIdBase; out vec4 frag;
vec3 idc(uint id){ return vec3(float(id&255u),float((id>>8)&255u),float((id>>16)&255u))/255.0; }
void main(){ vec4 c=texture(uTex,uv); if(c.a*uAlpha<0.02) discard; if(uPick==1){ frag=vec4(idc(uIdBase),1.0); return; } frag=vec4(c.rgb,c.a*uAlpha); })";

static unsigned compile(unsigned type, const char* src) {
    unsigned s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr); glCompileShader(s);
    int ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[2048]; glGetShaderInfoLog(s, sizeof log, nullptr, log); Log::error("shader compile: %s", log); }
    return s;
}
static unsigned link(const char* name, const char* vs, const char* fs, const char* gs = nullptr) {
    unsigned p = glCreateProgram();
    unsigned a = compile(GL_VERTEX_SHADER, vs), b = compile(GL_FRAGMENT_SHADER, fs), c = gs ? compile(GL_GEOMETRY_SHADER, gs) : 0;
    glAttachShader(p, a); glAttachShader(p, b); if (c) glAttachShader(p, c);
    glLinkProgram(p);
    int ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { char log[2048]; glGetProgramInfoLog(p, sizeof log, nullptr, log); Log::error("shader link (%s): %s", name, log); }
    glDeleteShader(a); glDeleteShader(b); if (c) glDeleteShader(c);
    return p;
}
// uniform locations cached per (program, name literal): glGetUniformLocation was ~20 calls per mesh per frame
static int U(unsigned p, const char* n) {
    static std::unordered_map<uint64_t, int> cache;
    uint64_t k = ((uint64_t)p << 48) ^ (uint64_t)(uintptr_t)n;
    auto it = cache.find(k);
    if (it != cache.end()) return it->second;
    return cache[k] = glGetUniformLocation(p, n);
}
static void setCol(unsigned p, const char* n, const Col& c, float a = -1) { glUniform4f(U(p, n), c.r, c.g, c.b, a < 0 ? c.a : a); }
static void setMat(unsigned p, const char* n, const M4& m) { float f[16]; m.toFloat(f); glUniformMatrix4fv(U(p, n), 1, GL_FALSE, f); }

// ================================================================ setup
bool Renderer::init() {
    progMesh = link("mesh", kMeshVS, kMeshFS);
    progLine = link("line", kLineVS, kLineFS, kGS);
    progDLine = link("dline", kDLineVS, kLineFS, kGS);
    progPoint = link("point", kPointVS, kPointFS);
    progBg = link("bg", kBgVS, kBgFS); progCap = link("cap", kBgVS, kCapFS);
    progTex = link("tex", kTexVS, kTexFS);
    progTri = link("tri", kTriVS, kTriFS);
    for (unsigned p : {progLine, progDLine}) { glUseProgram(p); glUniform1i(U(p, "uDepth"), 1); glUniform1i(U(p, "uHid"), 0); }   // unit 0 holds the state buffer
    glUseProgram(0);
    glGenVertexArrays(1, &dynVao); glGenBuffers(1, &dynVbo);
    glBindVertexArray(dynVao); glBindBuffer(GL_ARRAY_BUFFER, dynVbo);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(DV), (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(DV), (void*)12);
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(DV), (void*)28);
    glGenVertexArrays(1, &quadVao); glGenBuffers(1, &quadVbo);
    glBindVertexArray(quadVao); glBindBuffer(GL_ARRAY_BUFFER, quadVbo);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 20, (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 20, (void*)12);
    glGenVertexArrays(1, &emptyVao);
    glGenBuffers(1, &stateBuf); glGenTextures(1, &stateTex);
    glBindVertexArray(0);
    return true;
}

void Renderer::shutdown() {
    for (auto& kv : meshes) { auto& g = kv.second; glDeleteBuffers(1, &g.vbo); glDeleteBuffers(1, &g.ibo); glDeleteBuffers(1, &g.evbo); glDeleteVertexArrays(1, &g.vao); glDeleteVertexArrays(1, &g.evao); if (g.fvbo) { glDeleteBuffers(1, &g.fvbo); glDeleteVertexArrays(1, &g.fvao); } }
    meshes.clear();
}

void Renderer::resize(int w, int h) {
    w = std::max(1, w); h = std::max(1, h);
    if (w == W && h == H && msFbo) return;
    W = w; H = h;
    if (!msFbo) { glGenFramebuffers(1, &msFbo); glGenRenderbuffers(1, &msColor); glGenRenderbuffers(1, &msDepth);
        glGenFramebuffers(1, &resolveFbo); glGenTextures(1, &resolveTex);
        glGenFramebuffers(1, &pickFbo); glGenTextures(1, &pickTex); glGenRenderbuffers(1, &pickDepth); }
    int samples = 4;
    glBindRenderbuffer(GL_RENDERBUFFER, msColor); glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, W, H);
    glBindRenderbuffer(GL_RENDERBUFFER, msDepth); glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH24_STENCIL8, W, H);
    glBindFramebuffer(GL_FRAMEBUFFER, msFbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, msColor);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, msDepth);
    glBindTexture(GL_TEXTURE_2D, resolveTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, resolveFbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, resolveTex, 0);
    glBindTexture(GL_TEXTURE_2D, pickTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindRenderbuffer(GL_RENDERBUFFER, pickDepth); glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, W, H);
    glBindFramebuffer(GL_FRAMEBUFFER, pickFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, pickTex, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, pickDepth);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) Log::error("pick framebuffer incomplete");
    if (!edFbo) { glGenFramebuffers(1, &edFbo); glGenTextures(1, &edTex); }       // exact surface depth for the hidden edges
    glBindTexture(GL_TEXTURE_2D, edTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH32F_STENCIL8, W, H, 0, GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
    glBindFramebuffer(GL_FRAMEBUFFER, edFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, edTex, 0); glDrawBuffer(GL_NONE); glReadBuffer(GL_NONE);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) Log::error("edge depth framebuffer incomplete");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// ================================================================ ids
unsigned Renderer::allocIds(unsigned n, PK kind, int owner, int first) {
    if (!n) return 0;
    Range r{nextId, n, kind, owner, first};
    pickRanges.push_back(r);
    nextId += n;
    return r.base;
}
Sel Renderer::decode(unsigned id) const {
    if (!id) return {};
    // ranges are sorted by base
    size_t lo = 0, hi = pickRanges.size();
    while (lo < hi) { size_t m = (lo + hi) / 2; if (pickRanges[m].base + pickRanges[m].count <= id) lo = m + 1; else hi = m; }
    if (lo >= pickRanges.size()) return {};
    const Range& r = pickRanges[lo];
    if (id < r.base || id >= r.base + r.count) return {};
    Sel s; s.kind = r.kind; s.owner = r.owner; s.sub = r.first + (int)(id - r.base);
    return s;
}

// ================================================================ meshes
static const std::shared_ptr<MeshData>& shownOf(const Body& b) { return io::shown(b.mesh, b.meshOnly && S().meshSmooth, S().meshAngle); }
Renderer::GpuMesh* Renderer::gpu(const std::shared_ptr<MeshData>& m) {
    if (!m) return nullptr;
    auto it = meshes.find(m.get());
    if (it != meshes.end()) {
        if (!it->second.src.expired() && it->second.src.lock() == m) return &it->second;
        auto& g = it->second;
        glDeleteBuffers(1, &g.vbo); glDeleteBuffers(1, &g.ibo); glDeleteBuffers(1, &g.evbo); glDeleteVertexArrays(1, &g.vao); glDeleteVertexArrays(1, &g.evao); if (g.fvbo) { glDeleteBuffers(1, &g.fvbo); glDeleteVertexArrays(1, &g.fvao); }
        meshes.erase(it);
    }
    GpuMesh g; g.src = m;
    size_t nv = m->pos.size() / 3;
    std::vector<float> buf(nv * 7, 0.f);
    std::vector<float> faceOf(nv, 1.f);
    for (size_t t = 0; t < m->triFace.size(); t++) for (int k = 0; k < 3; k++) faceOf[m->idx[3 * t + k]] = (float)m->triFace[t];
    for (size_t i = 0; i < nv; i++) {
        memcpy(&buf[i * 7], &m->pos[i * 3], 12);
        if (m->nrm.size() >= (i + 1) * 3) memcpy(&buf[i * 7 + 3], &m->nrm[i * 3], 12);
        buf[i * 7 + 6] = faceOf[i];
    }
    glGenVertexArrays(1, &g.vao); glGenBuffers(1, &g.vbo); glGenBuffers(1, &g.ibo);
    glBindVertexArray(g.vao);
    glBindBuffer(GL_ARRAY_BUFFER, g.vbo); glBufferData(GL_ARRAY_BUFFER, buf.size() * 4, buf.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 28, (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 28, (void*)12);
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, 28, (void*)24);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.ibo); glBufferData(GL_ELEMENT_ARRAY_BUFFER, m->idx.size() * 4, m->idx.data(), GL_STATIC_DRAW);
    g.nIdx = (int)m->idx.size();
    std::vector<float> eb;
    for (size_t e = 0; e < m->edges.size(); e++) {
        auto& pl = m->edges[e];
        for (size_t i = 3; i < pl.size(); i += 3) {
            eb.insert(eb.end(), {pl[i - 3], pl[i - 2], pl[i - 1], (float)(e + 1), pl[i], pl[i + 1], pl[i + 2], (float)(e + 1)});
        }
    }
    glGenVertexArrays(1, &g.evao); glGenBuffers(1, &g.evbo);
    glBindVertexArray(g.evao);
    glBindBuffer(GL_ARRAY_BUFFER, g.evbo); glBufferData(GL_ARRAY_BUFFER, eb.size() * 4, eb.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 16, (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 16, (void*)12);
    g.nEdgeVerts = (int)(eb.size() / 4);
    glBindVertexArray(0);
    auto res = meshes.emplace(m.get(), g);
    return &res.first->second;
}

void Renderer::collectGarbage() {
    for (auto it = meshes.begin(); it != meshes.end();) {
        if (it->second.src.expired()) {
            auto& g = it->second;
            glDeleteBuffers(1, &g.vbo); glDeleteBuffers(1, &g.ibo); glDeleteBuffers(1, &g.evbo); glDeleteVertexArrays(1, &g.vao); glDeleteVertexArrays(1, &g.evao); if (g.fvbo) { glDeleteBuffers(1, &g.fvbo); glDeleteVertexArrays(1, &g.fvao); }
            it = meshes.erase(it);
        } else ++it;
    }
}

unsigned Renderer::texture(const Document* d, const std::string& blob, int* w, int* h) {
    auto it = textures.find(blob);
    if (it != textures.end()) return it->second;
    unsigned tex = 0;
    if (d) {
        auto b = d->blobs.find(blob);
        if (b != d->blobs.end()) {
            int iw, ih, n;
            unsigned char* px = stbi_load_from_memory((const unsigned char*)b->second.data(), (int)b->second.size(), &iw, &ih, &n, 4);
            if (px) {
                glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, iw, ih, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
                glGenerateMipmap(GL_TEXTURE_2D);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                stbi_image_free(px);
                if (w) *w = iw; if (h) *h = ih;
            }
        }
    }
    textures[blob] = tex;
    return tex;
}

void Renderer::uploadState(const std::vector<unsigned char>& s) {
    glBindBuffer(GL_TEXTURE_BUFFER, stateBuf);
    glBufferData(GL_TEXTURE_BUFFER, std::max<size_t>(1, s.size()), s.empty() ? nullptr : s.data(), GL_STREAM_DRAW);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_BUFFER, stateTex);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_R8UI, stateBuf);
}

void Renderer::setCommon(unsigned p, const DrawCtx& ctx) {
    double c[4] = {ctx.clipPlane[0], ctx.clipPlane[1], ctx.clipPlane[2], ctx.clipPlane[3]};
    if (model) { double k[4]; for (int i = 0; i < 4; i++) { k[i] = 0; for (int r = 0; r < 4; r++) k[i] += c[r] * (*model)(r, i); } for (int i = 0; i < 4; i++) c[i] = k[i]; }   // the plane in the body's own frame
    glUniform4f(U(p, "uClip"), (float)c[0], (float)c[1], (float)c[2], (float)c[3]);
    glUniform1i(U(p, "uClipOn"), ctx.clip && !uncut ? 1 : 0);
    setMat(p, "uMVP", model ? lastVP * *model : lastVP);
}
void Renderer::setView(unsigned p) { setMat(p, "uView", model ? lastCam.view() * *model : lastCam.view()); setMat(p, "uModel", model ? *model : M4()); }

// ================================================================ drawing
void Renderer::drawDyn(const std::vector<DV>& v, unsigned mode, float width, bool pick, const DrawCtx& ctx, bool depthTest) {
    if (v.empty()) return;
    unsigned p = mode == GL_POINTS ? progPoint : mode == GL_TRIANGLES ? progTri : progDLine;
    glUseProgram(p);
    setCommon(p, ctx);
    glUniform1i(U(p, "uPick"), pick ? 1 : 0);
    if (mode == GL_POINTS) glUniform1f(U(p, "uPointSize"), width);
    else if (mode != GL_TRIANGLES) { glUniform2f(U(p, "uViewport"), (float)W, (float)H); glUniform1f(U(p, "uWidth"), width); glUniform1i(U(p, "uDyn"), 1); glUniform1f(U(p, "uDash"), 0.f); }
    if (!depthTest) glDisable(GL_DEPTH_TEST);
    glBindVertexArray(dynVao); glBindBuffer(GL_ARRAY_BUFFER, dynVbo);
    glBufferData(GL_ARRAY_BUFFER, v.size() * sizeof(DV), v.data(), GL_STREAM_DRAW);
    glDrawArrays(mode, 0, (int)v.size());
    if (!depthTest) glEnable(GL_DEPTH_TEST);
}

void Renderer::drawMesh(const std::shared_ptr<MeshData>& m, const Col& col, float alpha, const std::vector<unsigned char>& fs,
                        const std::vector<unsigned char>& es, unsigned faceBase, unsigned edgeBase, bool pick, const DrawCtx& ctx, bool edges, int bodyState) {
    GpuMesh* g = gpu(m); if (!g) return;
    const Palette& P = S().pal();
    if (g->nIdx && (!pick || faceBase)) {
        glUseProgram(progMesh); setCommon(progMesh, ctx);
        setView(progMesh);
        setCol(progMesh, "uColor", col, alpha); setCol(progMesh, "uHover", P.get("hover")); setCol(progMesh, "uSel", P.get("select"));
        glUniform1i(U(progMesh, "uPick"), pick ? 1 : 0); glUniform1ui(U(progMesh, "uIdBase"), faceBase);
        glUniform1i(U(progMesh, "uMode"), (ctx.analysis >= 1 && ctx.analysis <= 3) || ctx.analysis == 5 ? ctx.analysis : 0);
        glUniform3f(U(progMesh, "uPull"), (float)ctx.pullDir.x, (float)ctx.pullDir.y, (float)ctx.pullDir.z);
        glUniform1i(U(progMesh, "uBodyState"), bodyState);
        uploadState(fs); glUniform1i(U(progMesh, "uState"), 0); glUniform1i(U(progMesh, "uUseState"), fs.empty() ? 0 : 1);
        glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(1.f, 1.f);
        glBindVertexArray(g->vao); glDrawElements(GL_TRIANGLES, g->nIdx, GL_UNSIGNED_INT, nullptr);
        glDisable(GL_POLYGON_OFFSET_FILL);
    }
    if (edges && (S().showEdges || pick) && g->nEdgeVerts && (!pick || edgeBase)) {
        glUseProgram(progLine); setCommon(progLine, ctx);
        glUniform2f(U(progLine, "uViewport"), (float)W, (float)H);
        glUniform1f(U(progLine, "uWidth"), pick ? std::max(7.f, S().edgeWidth * 4) : S().edgeWidth);
        Col ec = P.get("edge");
        setCol(progLine, "uColor", ec, alpha < 1 ? alpha : ec.a); setCol(progLine, "uHover", P.get("hover")); setCol(progLine, "uSel", P.get("select"));
        glUniform1i(U(progLine, "uPick"), pick ? 1 : 0); glUniform1ui(U(progLine, "uIdBase"), edgeBase);
        glUniform1i(U(progLine, "uDyn"), 0); glUniform1f(U(progLine, "uDash"), 0.f); glUniform1i(U(progLine, "uHid"), edgeDepth && !pick ? 1 : 0);
        if (edgeDepth && !pick) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, edTex); glActiveTexture(GL_TEXTURE0); }
        glUniform1i(U(progLine, "uBodyState"), bodyState & 2 ? 2 : 0);
        uploadState(es); glUniform1i(U(progLine, "uState"), 0); glUniform1i(U(progLine, "uUseState"), es.empty() ? 0 : 1);
        glBindVertexArray(g->evao); glDrawArrays(GL_LINES, 0, g->nEdgeVerts);
    }
}

// the flat face where the section plane cuts a solid: fill the closed outline by winding (one triangle per piece of outline, all from one point), then paint the plane there
// the outline of a cut face: where the triangles cross the plane. Kept per mesh and plane, a still picture needs it once
const Renderer::CutLines& Renderer::cutLines(const std::shared_ptr<MeshData>& m, const double pl[4]) {
    static std::map<const MeshData*, CutLines> kept; if (kept.size() > 3000) kept.clear(); CutLines& c = kept[m.get()];
    if (c.stamp == m->gpuStamp && c.n == m->idx.size() && c.src.lock() == m && std::equal(pl, pl + 4, c.pl)) return c;
    c.src = m; c.stamp = m->gpuStamp; c.n = m->idx.size(); std::copy(pl, pl + 4, c.pl); c.seg.clear(); std::vector<float> h(m->pos.size() / 3);
    for (size_t i = 0; i < h.size(); i++) h[i] = (float)(pl[0] * m->pos[3 * i] + pl[1] * m->pos[3 * i + 1] + pl[2] * m->pos[3 * i + 2] + pl[3]);
    // Every piece runs in the sense of its triangle, and a point is worked out the same way from both sides of an edge, so equal points are equal to the last bit
    using P3 = std::array<float, 3>; auto at = [&](uint32_t v) { return P3{m->pos[3 * v], m->pos[3 * v + 1], m->pos[3 * v + 2]}; };
    auto cross = [&](uint32_t a, uint32_t b) { P3 p = at(a), q = at(b); float ha = h[a], hb = h[b]; if (q < p) { std::swap(p, q); std::swap(ha, hb); } float t = ha / (ha - hb); P3 o; for (int k = 0; k < 3; k++) o[k] = p[k] + t * (q[k] - p[k]) + 0.f; return o; };
    for (size_t k = 0; k + 2 < m->idx.size(); k += 3) { uint32_t v[3] = {m->idx[k], m->idx[k + 1], m->idx[k + 2]}; bool s[3] = {h[v[0]] >= 0, h[v[1]] >= 0, h[v[2]] >= 0}; if (s[0] == s[1] && s[1] == s[2]) continue;
        P3 from{}, to{}; for (int e = 0; e < 3; e++) { int a = e, b = (e + 1) % 3; if (s[a] != s[b]) (s[a] ? from : to) = cross(v[a], v[b]); } if (from == to) continue; c.seg.insert(c.seg.end(), from.begin(), from.end()); c.seg.insert(c.seg.end(), to.begin(), to.end()); }
    // Close the outline: where two faces do not meet exactly, an end is joined to the nearest start. After that the loops have no gap and the fill has no stray lines
    c.join.clear(); std::map<P3, int> open; for (size_t i = 0; i + 5 < c.seg.size(); i += 6) { open[P3{c.seg[i], c.seg[i + 1], c.seg[i + 2]}]--; open[P3{c.seg[i + 3], c.seg[i + 4], c.seg[i + 5]}]++; }
    std::vector<P3> ends, starts; for (auto& o : open) for (int k = 0; k < std::abs(o.second); k++) (o.second > 0 ? ends : starts).push_back(o.first);
    if (!ends.empty()) {
        auto d2 = [](const P3& a, const P3& b) { double q = 0; for (int k = 0; k < 3; k++) q += ((double)a[k] - b[k]) * ((double)a[k] - b[k]); return q; };
        std::vector<char> used(starts.size(), 0); std::vector<std::pair<double, std::pair<int, int>>> near; const size_t N = ends.size();
        if (N <= 1500) { near.reserve(N * std::min<size_t>(N, 8)); for (size_t i = 0; i < N; i++) { std::vector<std::pair<double, int>> q(N); for (size_t k = 0; k < N; k++) q[k] = {d2(ends[i], starts[k]), (int)k}; size_t n = std::min<size_t>(N, 8); std::partial_sort(q.begin(), q.begin() + n, q.end()); for (size_t k = 0; k < n; k++) near.push_back({q[k].first, {(int)i, q[k].second}}); } std::sort(near.begin(), near.end()); }
        std::vector<char> done(N, 0); auto add = [&](size_t i, size_t k) { done[i] = used[k] = 1; c.join.insert(c.join.end(), ends[i].begin(), ends[i].end()); c.join.insert(c.join.end(), starts[k].begin(), starts[k].end()); };
        for (auto& q : near) if (!done[q.second.first] && !used[q.second.second]) add(q.second.first, q.second.second);                                 // the closest pairs first
        for (size_t i = 0; i < N; i++) if (!done[i]) { size_t b = N; double bd = 1e300; for (size_t k = 0; k < N; k++) if (!used[k]) { double d = d2(ends[i], starts[k]); if (d < bd) { bd = d; b = k; } } if (b < N) add(i, b); }
    }
    return c;
}
// direction and width of the hatch lines: the same for every part of a kind ("screw 3" and "screw 4")
static void hatchOf(const std::string& name, float& dir, float& pitch) { unsigned h = section::hash(section::kind(name)); dir = (h >> 8) & 1 ? 1.f : -1.f; pitch = 0.75f + 0.25f * ((h >> 10) % 3); }
void Renderer::drawCap(const std::shared_ptr<MeshData>& m, const Col& colour, const DrawCtx& ctx, const std::string& name) {
    int style = ctx.cutStyle < 0 ? S().cutStyle : ctx.cutStyle; float dir = 1, pitch = 1; hatchOf(name, dir, pitch); Col col = style == 1 ? section::colour(capTone) : Col{colour.r * .86f + .10f, colour.g * .86f + .10f, colour.b * .86f + .10f, 1};
    // only where the plane really goes through this body: hair cracks between its faces would leave dots of the cut colour elsewhere
    double pl[4]; { const double* w = ctx.clipPlane; const M4 M = model ? *model : M4(); for (int k = 0; k < 4; k++) pl[k] = w[0] * M(0, k) + w[1] * M(1, k) + w[2] * M(2, k) + (k == 3 ? w[3] : 0); }
    const CutLines& cut = cutLines(m, pl); const std::vector<float>& s = cut.seg; if (s.empty()) return;
    V3 lo(1e300, 1e300, 1e300), hi(-1e300, -1e300, -1e300); for (size_t i = 0; i + 2 < s.size(); i += 3) { V3 p(s[i], s[i + 1], s[i + 2]); if (model) p = model->point(p); lo = V3(std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)); hi = V3(std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)); }
    const double eps = 0.5 * lastCam.pixelSize(lastCam.target) + 1e-4 * (hi - lo).len();
    std::vector<DV> fan; fan.reserve((s.size() + cut.join.size()) / 2); auto put = [&](const float* q) { V3 p(q[0], q[1], q[2]); if (model) p = model->point(p); fan.push_back({(float)p.x, (float)p.y, (float)p.z, 0, 0, 0, 1, 0.f}); };
    for (const std::vector<float>* a : {&s, &cut.join}) for (size_t i = 0; i + 5 < a->size(); i += 6) { put(s.data()); put(a->data() + i); put(a->data() + i + 3); }
    glEnable(GL_STENCIL_TEST); glStencilMask(0xFF); glClearStencil(0); glClear(GL_STENCIL_BUFFER_BIT); glDisable(GL_CLIP_DISTANCE0);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE); glDepthMask(GL_FALSE); glStencilFunc(GL_ALWAYS, 0, 0xFF);
    glStencilOpSeparate(GL_FRONT, GL_KEEP, GL_KEEP, GL_DECR_WRAP); glStencilOpSeparate(GL_BACK, GL_KEEP, GL_KEEP, GL_INCR_WRAP);
    { DrawCtx c1; c1.clip = false; const M4* was = model; model = nullptr; drawDyn(fan, GL_TRIANGLES, 1.f, false, c1, false); model = was; }
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE); glDepthMask(GL_TRUE); glEnable(GL_DEPTH_TEST); glDisable(GL_CLIP_DISTANCE0);
    glStencilFunc(GL_NOTEQUAL, 0, 0xFF); glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glUseProgram(progCap); setMat(progCap, "uInv", lastVP.inverse()); setMat(progCap, "uMVP", lastVP); setCol(progCap, "uColor", col); glUniform1i(U(progCap, "uStyle"), style); glUniform1f(U(progCap, "uDir"), dir); glUniform1f(U(progCap, "uPitch"), (float)(lastCam.pixelSize(lastCam.target) * std::max(9.0, H / 110.0) * pitch));
    glUniform4f(U(progCap, "uPlane"), (float)ctx.clipPlane[0], (float)ctx.clipPlane[1], (float)ctx.clipPlane[2], (float)ctx.clipPlane[3]);
    glUniform3f(U(progCap, "uLo"), (float)(lo.x - eps), (float)(lo.y - eps), (float)(lo.z - eps)); glUniform3f(U(progCap, "uHi"), (float)(hi.x + eps), (float)(hi.y + eps), (float)(hi.z + eps));
    glBindVertexArray(emptyVao); glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisable(GL_STENCIL_TEST);
    if (!name.empty() && S().showEdges) {                             // dark outline, a hair in front of the cut face
        const double* w = ctx.clipPlane; std::vector<DV> v; v.reserve(s.size() / 3); V3 n(w[0], w[1], w[2]), off = n * (-0.8 * lastCam.pixelSize(lastCam.target) / std::max(1e-9, n.len())); Col k = style ? Col{.06f, .06f, .07f, 1} : Col{col.r * .22f, col.g * .22f, col.b * .22f, 1};
        for (size_t i = 0; i + 2 < s.size(); i += 3) { V3 p(s[i], s[i + 1], s[i + 2]); if (model) p = model->point(p); p = p + off; v.push_back({(float)p.x, (float)p.y, (float)p.z, k.r, k.g, k.b, k.a, 0.f}); }
        DrawCtx c2; c2.clip = false; const M4* was = model; model = nullptr; drawDyn(v, GL_LINES, std::max(1.4f, S().edgeWidth * 1.25f), false, c2, true); model = was;
    }
    glEnable(GL_CLIP_DISTANCE0);
}

// flow lines: thin dark isoparms over the shaded body, depth-tested like the edges
void Renderer::drawFlow(const std::shared_ptr<MeshData>& m, float alpha, const DrawCtx& ctx) {
    GpuMesh* g = gpu(m); if (!g) return;
    if (g->flowSp != m->flowSpacing) {
        std::vector<float> fb; fb.reserve(m->flow.size() / 3 * 4);
        for (size_t i = 0; i + 2 < m->flow.size(); i += 3) fb.insert(fb.end(), {m->flow[i], m->flow[i + 1], m->flow[i + 2], 0.f});
        if (!g->fvao) { glGenVertexArrays(1, &g->fvao); glGenBuffers(1, &g->fvbo); }
        glBindVertexArray(g->fvao);
        glBindBuffer(GL_ARRAY_BUFFER, g->fvbo); glBufferData(GL_ARRAY_BUFFER, fb.size() * 4, fb.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 16, (void*)0);
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 16, (void*)12);
        g->nFlowVerts = (int)(fb.size() / 4); g->flowSp = m->flowSpacing;
        glBindVertexArray(0);
    }
    if (!g->nFlowVerts) return;
    glUseProgram(progLine); setCommon(progLine, ctx);
    glUniform2f(U(progLine, "uViewport"), (float)W, (float)H);
    glUniform1f(U(progLine, "uWidth"), 1.0f);
    setCol(progLine, "uColor", Col{0.04f, 0.045f, 0.05f, 1.f}, 0.55f * alpha);
    glUniform1i(U(progLine, "uPick"), 0); glUniform1ui(U(progLine, "uIdBase"), 0);
    glUniform1i(U(progLine, "uDyn"), 0); glUniform1f(U(progLine, "uDash"), 0.f);
    glUniform1i(U(progLine, "uBodyState"), 0); glUniform1i(U(progLine, "uUseState"), 0); glUniform1i(U(progLine, "uHid"), 0);
    glEnable(GL_BLEND); glDepthMask(GL_FALSE);
    glBindVertexArray(g->fvao); glDrawArrays(GL_LINES, 0, g->nFlowVerts);
    glDepthMask(GL_TRUE);
}

static unsigned char stateOf(const DrawCtx& ctx, PK k, int owner, int sub) {
    unsigned char s = 0;
    Sel q{k, owner, sub};
    if (ctx.hover == q) s |= 1;
    if (ctx.selection && ctx.selection->count(q)) s |= 2;
    return s;
}

void Renderer::drawScene(const ModelState& stc, const Camera& cam, const DrawCtx& ctx, bool pick, bool previewPass) {
    ModelState& st = const_cast<ModelState&>(stc);
    const Palette& P = S().pal();
    const bool sketchMode = ctx.activeSketch >= 0;
    std::vector<DV> lines, pts, dashed;
    auto push = [](std::vector<DV>& v, const V3& p, const Col& c, float id) { v.push_back({(float)p.x, (float)p.y, (float)p.z, c.r, c.g, c.b, c.a, id}); };
    auto gp2v = [](const gp_Pnt& p) { return V3(p.X(), p.Y(), p.Z()); };

    // ---------------- bodies (opaque first, then see-through ones without depth writes so what is behind shows)
    auto opacityOf = [&](int id) { { auto f = ctx.fade.find(id); if (f != ctx.fade.end()) return f->second; } if (!ctx.doc) return 1.f; auto it = ctx.doc->bodyProps.find(id); return it != ctx.doc->bodyProps.end() ? it->second.opacity : 1.f; };
    // owners with a selection or the hover: only those need per-face / per-edge / per-vertex state (saves an upload per body)
    std::unordered_set<int> touched;
    if (ctx.selection) for (auto& s : *ctx.selection) touched.insert(s.owner);
    if (ctx.hover.kind != PK::None) touched.insert(ctx.hover.owner);
    ensureMeshes(st.bodies);
    for (int pass = 0; pass < 2; pass++)
    for (auto& b : st.bodies) {
        if (!b.visible || ctx.hiddenBodies.count(b.id)) continue;
        float op = previewPass ? 1.f : opacityOf(b.id);
        if ((pass == 1) != (op < 0.999f)) continue;
        if (!b.meshOnly) ensureMesh(b);
        if (!b.mesh) continue;
        model = nullptr; if (ctx.poses) { auto q = ctx.poses->find(b.id); if (q != ctx.poses->end()) model = &q->second; }
        uncut = ctx.whole.count(b.id) > 0;
        std::shared_ptr<MeshData> shown = shownOf(b); if (ctx.meshes) { auto q = ctx.meshes->find(b.id); if (q != ctx.meshes->end()) shown = q->second; }
       
        auto place = [&](const V3& p) { return model ? model->point(p) : p; };
        Col c = b.meshOnly ? P.get("body") : (b.surface ? P.get("surface") : P.get("body"));
        if (ctx.doc) { auto it = ctx.doc->bodyProps.find(b.id); if (it != ctx.doc->bodyProps.end() && it->second.color.a > 0) c = it->second.color; }
        { auto it = ctx.recolor.find(b.id); if (it != ctx.recolor.end()) c = it->second; }
        float alpha = (previewPass ? 0.45f : (sketchMode ? 0.55f : 1.f)) * op;
        if (previewPass) c = P.get("accent");
        int nf = std::max(1, b.mesh->nFaces), ne = (int)b.mesh->edges.size();
        unsigned fb = 0, eb = 0;
        if (pick && !previewPass) {
            if (ctx.pickMask & (PM_Face | PM_Body)) fb = allocIds(nf, (ctx.pickMask & PM_Face) ? PK::Face : PK::Body, b.id, 1);
            if (ctx.pickMask & PM_Edge) eb = allocIds(std::max(1, ne), PK::Edge, b.id, 1);
            if ((ctx.pickMask & PM_Body) && !(ctx.pickMask & PM_Face) && fb) { pickRanges.back().first = 1; }
        }
        std::vector<unsigned char> fs, es;
        int bodyState = ctx.tint.count(b.id) ? 1 : 0;
        const bool hot = touched.count(b.id) > 0;
        if (!pick && !previewPass && hot) {
            fs.assign(nf + 1, 0); es.assign(ne + 1, 0);
            if (ctx.hover.owner == b.id) {
                if (ctx.hover.kind == PK::Face && ctx.hover.sub <= nf) fs[ctx.hover.sub] |= 1;
                if (ctx.hover.kind == PK::Edge && ctx.hover.sub <= ne) es[ctx.hover.sub] |= 1;
                if (ctx.hover.kind == PK::Body) bodyState |= 1;
            }
            if (ctx.selection) for (auto& s : *ctx.selection) if (s.owner == b.id) {
                if (s.kind == PK::Face && s.sub <= nf) fs[s.sub] |= 2;
                else if (s.kind == PK::Edge && s.sub <= ne) es[s.sub] |= 2;
                else if (s.kind == PK::Body) bodyState |= 2;
            }
        }
        if (previewPass || (pick && !fb && !eb)) {
            if (previewPass && !pick) {
                glEnable(GL_BLEND); glDepthMask(GL_FALSE);
                drawMesh(shown, c, alpha, fs, es, 0, 0, false, ctx, true, 0);
                glDepthMask(GL_TRUE);
            }
            continue;
        }
        // pick: draw faces even if only edges are pickable so edges get occluded properly
        if (pick && !fb) {
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
            drawMesh(shown, c, 1, fs, es, 1, 0, true, ctx, false, 0);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        }
        if (alpha < 1 && !pick) { glDepthMask(GL_TRUE); }
        bool seeThrough = pass == 1 && !pick;
        edgeDepth = !pick && !seeThrough && S().showEdges;
        if (seeThrough) {                     // depth first, then colour on the nearest layer only: a glass panel is
            glEnable(GL_BLEND);                // blended once even where its triangles overlap (no dark blotches)
            glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE); glDepthMask(GL_TRUE);
            drawMesh(shown, c, alpha, fs, es, fb, eb, pick, ctx, true, bodyState);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE); glDepthMask(GL_FALSE);
        }
        drawMesh(shown, c, alpha, fs, es, fb, eb, pick, ctx, true, bodyState);
        if (seeThrough) glDepthMask(GL_TRUE);
        if (ctx.clip && !uncut && !pick && !previewPass && !seeThrough && !b.surface && !b.meshOnly) { if ((ctx.cutStyle < 0 ? S().cutStyle : ctx.cutStyle) == 1) { auto& t = capScheme.of(st); auto q = t.find(b.id); capTone = q == t.end() ? 7 : q->second; } drawCap(shown, c, ctx, b.name); }
        if (S().showFlow && !pick && pass == 0 && !b.meshOnly) { ensureFlow(b, S().flowSpacing); drawFlow(b.mesh, alpha, ctx); }
        // vertices: hovered / selected only (or all in pick)
        if (!b.mesh->verts.empty()) {
            if (pick && (ctx.pickMask & PM_Vertex)) {
                unsigned vb = allocIds((unsigned)(b.mesh->verts.size() / 3), PK::Vertex, b.id, 1);
                for (size_t i = 0; i < b.mesh->verts.size() / 3; i++) push(pts, place(V3(b.mesh->verts[3 * i], b.mesh->verts[3 * i + 1], b.mesh->verts[3 * i + 2])), P.get("vertex"), (float)(vb + i));
            } else if (!pick && hot) {
                for (size_t i = 0; i < b.mesh->verts.size() / 3; i++) {
                    unsigned char s = stateOf(ctx, PK::Vertex, b.id, (int)i + 1);
                    if (s) push(pts, place(V3(b.mesh->verts[3 * i], b.mesh->verts[3 * i + 1], b.mesh->verts[3 * i + 2])), s & 2 ? P.get("select") : P.get("hover"), 0);
                }
            }
        }
    }

    edgeDepth = false; model = nullptr; uncut = false;

    // ---------------- form bodies
    for (auto& f : st.forms) {
        if (!f.visible) continue;
        if (!f.mesh || f.meshDisp != f.display) { f.mesh = f.cage.displayMesh(f.display); f.meshDisp = f.display; }
        bool editing = ctx.formEdit == f.id || ctx.formEdit == -2;
        bool cage = editing && f.display != 3;            // 3 = smooth only, no cage
        Col c = P.get("form");
        unsigned fb = 0;
        int nf = (int)f.cage.f.size();
        std::vector<unsigned char> fs;
        if (pick) {
            if (editing && (ctx.pickMask & PM_FormFace)) fb = allocIds(nf, PK::FormFace, f.id, 1);
            else if (ctx.pickMask & PM_Body) fb = allocIds(nf, PK::Body, f.id, 1);
        } else {
            if (touched.count(f.id)) {
                fs.assign(nf + 1, 0);
                for (int i = 1; i <= nf; i++) fs[i] = stateOf(ctx, PK::FormFace, f.id, i - 1);
            }
            if ((ctx.hover.kind == PK::Body && ctx.hover.owner == f.id) || stateOf(ctx, PK::Body, f.id, 0)) {
                unsigned char b = stateOf(ctx, PK::Body, f.id, 0) | (ctx.hover.kind == PK::Body && ctx.hover.owner == f.id ? 1 : 0);
                for (auto& v : fs) v |= b;
            }
        }
        // FormFace subs are 0-based cage face indices; mesh triFace is 1-based
        if (pick && fb) pickRanges.back().first = 0;
        drawMesh(f.mesh, c, previewPass ? 0.45f : 1.f, fs, {}, fb, 0, pick, ctx, false, 0);
        if (!editing) continue;
        auto E = f.cage.edges();
        unsigned eb = pick && cage && (ctx.pickMask & PM_FormEdge) ? allocIds((unsigned)E.size(), PK::FormEdge, f.id, 0) : 0;
        for (size_t i = 0; i < E.size(); i++) {
            auto a = E[i].first, b2 = E[i].second;
            unsigned char s = pick ? 0 : stateOf(ctx, PK::FormEdge, f.id, (int)i);
            if (!cage && !s) continue;
            if (pick && !eb) break;
            bool cr = f.cage.crease.count(E[i]) > 0;
            Col ec = s & 2 ? P.get("select") : s & 1 ? P.get("hover") : (cr ? P.get("construction") : P.get("sketch"));
            push(lines, V3(f.cage.v[3 * a], f.cage.v[3 * a + 1], f.cage.v[3 * a + 2]), ec, eb ? (float)(eb + i) : 0.f);
            push(lines, V3(f.cage.v[3 * b2], f.cage.v[3 * b2 + 1], f.cage.v[3 * b2 + 2]), ec, eb ? (float)(eb + i) : 0.f);
        }
        unsigned vb = pick && cage && (ctx.pickMask & PM_FormVert) ? allocIds((unsigned)f.cage.nv(), PK::FormVert, f.id, 0) : 0;
        for (int i = 0; i < f.cage.nv(); i++) {
            unsigned char s = pick ? 0 : stateOf(ctx, PK::FormVert, f.id, i);
            if (!cage && !s) continue;
            if (pick && !vb) break;
            push(pts, V3(f.cage.v[3 * i], f.cage.v[3 * i + 1], f.cage.v[3 * i + 2]), s & 2 ? P.get("select") : s & 1 ? P.get("hover") : P.get("vertex"), vb ? (float)(vb + i) : 0.f);
        }
    }

    // ---------------- construction geometry
    double gs = cam.dist * 0.22;
    // the origin has a fixed size in the model, so it grows and shrinks with the zoom (as drawn at the default view),
    // but never below a quarter of that on screen: zoomed far out it stays easy to pick
    // a small part gets small planes: half of its largest side to each side of the origin, so they never bury it
    double own = 0; { double mn[3] = {1e30, 1e30, 1e30}, mx[3] = {-1e30, -1e30, -1e30};
        for (auto& b : st.bodies) if (b.visible && b.mesh && b.mesh->bbMax[0] >= b.mesh->bbMin[0]) for (int k = 0; k < 3; k++) { mn[k] = std::min(mn[k], (double)b.mesh->bbMin[k]); mx[k] = std::max(mx[k], (double)b.mesh->bbMax[k]); }
        for (int k = 0; k < 3; k++) own = std::max(own, mx[k] - mn[k]); }
    double gsOrigin = std::max(own > 0 ? std::min(0.22 * 250.0, 0.5 * own / 0.55) : 0.22 * 250.0, gs * 0.25);
    for (auto& c : st.constructs) {
        bool show = c.visible || (ctx.pickMask & PM_CPlane && c.type == CType::Plane && c.id < 0 && !sketchMode && ctx.showProfiles);
        if (!show) continue;
        unsigned char s = pick ? 0 : stateOf(ctx, c.type == CType::Plane ? PK::CPlane : c.type == CType::Axis ? PK::CAxis : PK::CPoint, c.id, 0);
        if (c.type == CType::Plane) {
            unsigned id = pick && (ctx.pickMask & PM_CPlane) ? allocIds(1, PK::CPlane, c.id, 0) : 0;
            if (pick && !id) continue;
            double h = c.id < 0 ? gsOrigin * 0.55 : std::max(gs * 0.8, c.size);   // origin planes stay small and light
            gp_Pnt o = c.ax.Location(); gp_Vec X(c.ax.XDirection()), Y(c.ax.YDirection());
            V3 corners[4] = {gp2v(o.Translated(-X * h - Y * h)), gp2v(o.Translated(X * h - Y * h)), gp2v(o.Translated(X * h + Y * h)), gp2v(o.Translated(-X * h + Y * h))};
            Col fc = P.get("plane"); if (s & 2) fc = Col{P.get("select").r, P.get("select").g, P.get("select").b, 0.35f}; else if (s & 1) fc = Col{P.get("hover").r, P.get("hover").g, P.get("hover").b, 0.3f};
            std::vector<DV> tri;
            for (int k : {0, 1, 2, 0, 2, 3}) push(tri, corners[k], fc, (float)id);
            glDepthMask(GL_FALSE);
            if (pick) { glDepthMask(GL_TRUE); }
            drawDyn(tri, GL_TRIANGLES, 1, pick, ctx);
            glDepthMask(GL_TRUE);
            Col bc = s ? P.get("select") : Col{P.get("plane").r, P.get("plane").g, P.get("plane").b, c.id < 0 ? 0.45f : 0.9f};
            for (int k = 0; k < 4; k++) { push(lines, corners[k], bc, (float)id); push(lines, corners[(k + 1) % 4], bc, (float)id); }
        } else if (c.type == CType::Axis) {
            unsigned id = pick && (ctx.pickMask & PM_CAxis) ? allocIds(1, PK::CAxis, c.id, 0) : 0;
            if (pick && !id) continue;
            Col ac = c.id == -4 ? P.get("axisX") : c.id == -5 ? P.get("axisY") : c.id == -6 ? P.get("axisZ") : P.get("construction");
            if (s & 2) ac = P.get("select"); else if (s & 1) ac = P.get("hover");
            gp_Vec d(c.ax.Direction()); double h = (c.id < 0 ? gsOrigin : gs) * 1.6;
            push(lines, gp2v(c.ax.Location().Translated(-d * h)), ac, (float)id); push(lines, gp2v(c.ax.Location().Translated(d * h)), ac, (float)id);
        } else {
            unsigned id = pick && (ctx.pickMask & PM_CPoint) ? allocIds(1, PK::CPoint, c.id, 0) : 0;
            if (pick && !id) continue;
            push(pts, gp2v(c.ax.Location()), s ? P.get("select") : P.get("construction"), (float)id);
        }
    }

    // ---------------- canvases
    if (!previewPass) for (auto& cv : st.canvases) {
        if (!cv.visible) continue;
        int iw = 0, ih = 0;
        unsigned tex = texture(ctx.doc, cv.blob, &iw, &ih);
        if (!tex) continue;
        unsigned id = pick && (ctx.pickMask & PM_Canvas) ? allocIds(1, PK::Canvas, cv.id, 0) : 0;
        if (pick && !id) continue;
        double cr = std::cos(cv.rot * M_PI / 180), sr = std::sin(cv.rot * M_PI / 180);
        auto W2 = [&](double u, double v) { double x = cv.x + u * cr - v * sr, y = cv.y + u * sr + v * cr; return gp2v(toWorld(cv.plane, x, y)); };
        V3 q[4] = {W2(0, 0), W2(cv.w, 0), W2(cv.w, cv.h), W2(0, cv.h)};
        float u0 = cv.flipX ? 1.f : 0.f, u1 = 1 - u0, v0 = cv.flipY ? 0.f : 1.f, v1 = 1 - v0;
        float uv[4][2] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
        std::vector<float> buf;
        for (int k : {0, 1, 2, 0, 2, 3}) buf.insert(buf.end(), {(float)q[k].x, (float)q[k].y, (float)q[k].z, uv[k][0], uv[k][1]});
        glUseProgram(progTex); setMat(progTex, "uMVP", lastVP);
        glUniform1f(U(progTex, "uAlpha"), cv.alpha * ctx.canvasFade); glUniform1i(U(progTex, "uPick"), pick ? 1 : 0); glUniform1ui(U(progTex, "uIdBase"), id);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, tex); glUniform1i(U(progTex, "uTex"), 1); glActiveTexture(GL_TEXTURE0);
        glBindVertexArray(quadVao); glBindBuffer(GL_ARRAY_BUFFER, quadVbo); glBufferData(GL_ARRAY_BUFFER, buf.size() * 4, buf.data(), GL_STREAM_DRAW);
        glDepthMask(GL_FALSE); glDrawArrays(GL_TRIANGLES, 0, 6); glDepthMask(GL_TRUE);
        if (!pick && stateOf(ctx, PK::Canvas, cv.id, 0)) for (int k = 0; k < 4; k++) { push(lines, q[k], P.get("select"), 0); push(lines, q[(k + 1) % 4], P.get("select"), 0); }
    }

    // ---------------- sketches
    for (auto& sk : st.sketches) {
        bool active = sk.fid == ctx.activeSketch;
        if (!sk.visible && !active) continue;
        const SketchData& d = sk.data;
        // profiles
        // profiles: shown in the active sketch, for tools that take them, and (faint, selectable) on visible sketches
        if ((ctx.showProfiles || active || (ctx.pickMask & PM_Profile)) && !sk.profiles.empty() && !previewPass) {
            ensureProfileMeshes(sk);
            unsigned pb = pick && (ctx.pickMask & PM_Profile) ? allocIds((unsigned)sk.profiles.size(), PK::Profile, sk.fid, 0) : 0;
            for (size_t i = 0; i < sk.profMesh->size(); i++) {
                unsigned char s = pick ? 0 : stateOf(ctx, PK::Profile, sk.fid, (int)i);
                Col pc = P.get("profile");
                if (s & 2) pc = Col{P.get("select").r, P.get("select").g, P.get("select").b, 0.45f};
                else if (s & 1) pc = Col{P.get("hover").r, P.get("hover").g, P.get("hover").b, 0.35f};
                else if (!ctx.showProfiles) pc.a *= 0.6f;
                if (pick && !pb) continue;
                glDepthMask(GL_FALSE);
                if (pick) glDepthMask(GL_TRUE);
                drawMesh((*sk.profMesh)[i], pc, pc.a, {}, {}, pb ? pb + (unsigned)i : 0, 0, pick, ctx, false, 0);
                glDepthMask(GL_TRUE);
            }
        }
        unsigned eb = pick && (ctx.pickMask & PM_SkEnt) ? allocIds(d.next + 1, PK::SkEnt, sk.fid, 0) : 0;
        unsigned pb = pick && (ctx.pickMask & PM_SkPt) && active ? allocIds(d.next + 1, PK::SkPt, sk.fid, 0) : 0;
        Col base = active ? P.get("sketch") : Col{P.get("sketch").r, P.get("sketch").g, P.get("sketch").b, 0.75f};
        for (auto& e : d.ents) {
            if (e.t == SkT::Point) continue;
            unsigned char s = pick ? 0 : stateOf(ctx, PK::SkEnt, sk.fid, e.id);
            // sketch axes: pickable in the active sketch, drawn only when hovered / selected (the grid already shows them)
            if (d.isAxis(e.id) && (!active || (!pick && !s))) continue;
            Col c = e.cons ? P.get("construction") : e.proj ? Col{0.75f, 0.45f, 1.f, 1.f} : base;
            if (s & 2) c = P.get("select"); else if (s & 1) c = P.get("hover");
            auto t = d.tess(e, active ? 96 : 48);
            auto& dst = e.cons ? dashed : lines;
            for (size_t i = 1; i < t.size(); i++) {
                push(dst, gp2v(toWorld(sk.plane, t[i - 1].X(), t[i - 1].Y())), c, eb ? (float)(eb + e.id) : 0.f);
                push(dst, gp2v(toWorld(sk.plane, t[i].X(), t[i].Y())), c, eb ? (float)(eb + e.id) : 0.f);
            }
        }
        if (active || pick) {
            for (auto& p : d.pts) {
                unsigned char s = pick ? 0 : stateOf(ctx, PK::SkPt, sk.fid, p.id);
                Col c = p.fixed ? P.get("sketchFixed") : P.get("sketch");
                if (s & 2) c = P.get("select"); else if (s & 1) c = P.get("hover");
                if (active || pb) push(pts, gp2v(toWorld(sk.plane, p.x, p.y)), c, pb ? (float)(pb + p.id) : 0.f);
            }
        }
        for (auto& e : d.ents) if (e.t == SkT::Point) {
            unsigned char s = pick ? 0 : stateOf(ctx, PK::SkEnt, sk.fid, e.id);
            push(pts, gp2v(toWorld(sk.plane, d.P(e.p[0]).X(), d.P(e.p[0]).Y())), s ? P.get("select") : base, eb ? (float)(eb + e.id) : 0.f);
        }
    }

    float lw = S().sketchLineWidth * (pick ? 3.f : 1.f);
    if (pick) lw = std::max(lw, 8.f);
    drawDyn(lines, GL_LINES, lw, pick, ctx);
    if (!dashed.empty()) {
        glUseProgram(progDLine); glUniform1f(U(progDLine, "uDash"), pick ? 0.f : 6.f);
        // drawDyn resets dash; draw manually
        setCommon(progDLine, ctx);
        glUniform1i(U(progDLine, "uPick"), pick ? 1 : 0); glUniform2f(U(progDLine, "uViewport"), (float)W, (float)H);
        glUniform1f(U(progDLine, "uWidth"), lw); glUniform1i(U(progDLine, "uDyn"), 1);
        glBindVertexArray(dynVao); glBindBuffer(GL_ARRAY_BUFFER, dynVbo);
        glBufferData(GL_ARRAY_BUFFER, dashed.size() * sizeof(DV), dashed.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_LINES, 0, (int)dashed.size());
        glUniform1f(U(progDLine, "uDash"), 0.f);
    }
    drawDyn(pts, GL_POINTS, S().vertexSize * (pick ? 2.2f : 1.f), pick, ctx);
}

// depth of the opaque bodies, without the polygon offset: what hides an edge
void Renderer::drawEdgeDepth(const ModelState& stc, const DrawCtx& ctx) {
    ModelState& st = const_cast<ModelState&>(stc);
    glBindFramebuffer(GL_FRAMEBUFFER, edFbo); glViewport(0, 0, W, H);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDepthMask(GL_TRUE); glDisable(GL_SCISSOR_TEST); glDisable(GL_CULL_FACE); glDisable(GL_BLEND);
    glClear(GL_DEPTH_BUFFER_BIT);
    if (ctx.clip) glEnable(GL_CLIP_DISTANCE0);
    glUseProgram(progMesh); setCommon(progMesh, ctx); setView(progMesh);
    glUniform1i(U(progMesh, "uPick"), 1); glUniform1i(U(progMesh, "uState"), 0); glUniform1i(U(progMesh, "uUseState"), 0);
    uploadState({});
    for (auto& b : st.bodies) {
        if (!b.visible || ctx.hiddenBodies.count(b.id)) continue;
        { auto f = ctx.fade.find(b.id); if (f != ctx.fade.end()) { if (f->second < 0.999f) continue; } else if (ctx.doc) { auto it = ctx.doc->bodyProps.find(b.id); if (it != ctx.doc->bodyProps.end() && it->second.opacity < 0.999f) continue; } }
        if (!b.meshOnly) ensureMesh(b);
        if (!b.mesh) continue;
        auto mm = ctx.meshes ? ctx.meshes->find(b.id) : std::map<int, std::shared_ptr<MeshData>>::const_iterator(); const bool own = ctx.meshes && mm != ctx.meshes->end();
        GpuMesh* g = gpu(own ? mm->second : shownOf(b)); if (!g || !g->nIdx) continue;
        { const M4* was = model; const bool wasUncut = uncut; uncut = ctx.whole.count(b.id) > 0; model = nullptr; if (ctx.poses) { auto q = ctx.poses->find(b.id); if (q != ctx.poses->end()) model = &q->second; } if (model || was || uncut != wasUncut) { setCommon(progMesh, ctx); setView(progMesh); } }
        glBindVertexArray(g->vao); glDrawElements(GL_TRIANGLES, g->nIdx, GL_UNSIGNED_INT, nullptr);
        if (ctx.clip && !uncut && !b.surface && !b.meshOnly) { drawCap(own ? mm->second : shownOf(b), Col{0, 0, 0, 1}, ctx, std::string()); glUseProgram(progMesh); }
    }
    model = nullptr; uncut = false;
    glDisable(GL_CLIP_DISTANCE0);
}

void Renderer::render(const ModelState& st, const Camera& cam, const DrawCtx& ctx) {
    if (!msFbo) return;
    lastCam = cam; lastVP = cam.viewProj();
    const Palette& P = S().pal();
    if (S().showEdges && !st.bodies.empty()) drawEdgeDepth(st, ctx);
    glBindFramebuffer(GL_FRAMEBUFFER, msFbo);
    glViewport(0, 0, W, H);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST);
    Col bgT, bgB;
    S().background(bgT, bgB);   // the theme's gradient, or the user's solid colour / gradient (View > Background)
    glUseProgram(progBg); setCol(progBg, "uTop", bgT); setCol(progBg, "uBottom", bgB);
    glBindVertexArray(emptyVao); glDrawArrays(GL_TRIANGLES, 0, 3);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_PROGRAM_POINT_SIZE);
    if (ctx.clip) glEnable(GL_CLIP_DISTANCE0);

    // grid on the ground plane
    if (S().showGrid && ctx.activeSketch < 0) {
        std::vector<DV> g;
        // grid axes a/b span the plane perpendicular to the up axis (Z: XY, Y: XZ, X: YZ)
        int ia = ctx.upAxis == 'X' ? 1 : 0, ib = ctx.upAxis == 'Z' ? 1 : 2;
        auto at = [&](double a, double b) { double v[3] = {0, 0, 0}; v[ia] = a; v[ib] = b; return V3(v[0], v[1], v[2]); };
        double step = std::pow(10.0, std::floor(std::log10(std::max(1e-3, cam.dist / 8))));
        int n = 40;
        V3 c = cam.target; double ct[3] = {c.x, c.y, c.z};
        double cx = std::round(ct[ia] / step) * step, cy = std::round(ct[ib] / step) * step;
        Col minor = P.get("grid"), major = P.get("gridMajor");
        float op = S().gridOpacity;
        for (int i = -n; i <= n; i++) {
            bool mj = ((long long)std::llround((cx + i * step) / step)) % 10 == 0;
            bool mj2 = ((long long)std::llround((cy + i * step) / step)) % 10 == 0;
            for (int pass = 0; pass < 2; pass++) {
                bool isMajor = pass == 0 ? mj : mj2;
                Col col = isMajor ? major : minor;
                float fade = op * (1.f - (float)std::abs(i) / (n + 1));
                col.a *= fade;
                double a = (pass == 0 ? cx : cy) + i * step, lo = (pass == 0 ? cy : cx) - n * step, hi = (pass == 0 ? cy : cx) + n * step;
                V3 p0, p1;
                if (pass == 0) { p0 = at(a, lo); p1 = at(a, hi); }
                else { p0 = at(lo, a); p1 = at(hi, a); }
                g.push_back({(float)p0.x, (float)p0.y, (float)p0.z, col.r, col.g, col.b, col.a * 0.2f, 0});
                g.push_back({(float)p1.x, (float)p1.y, (float)p1.z, col.r, col.g, col.b, col.a * 0.2f, 0});
                // mid fade emphasised by duplicating as segments to centre
                (void)p1;
            }
        }
        glDepthMask(GL_FALSE); drawDyn(g, GL_LINES, 1.0f, false, ctx); glDepthMask(GL_TRUE);
    }

    drawScene(st, cam, ctx, false, false);
    if (ctx.preview) drawScene(*ctx.preview, cam, ctx, false, true);

    // overlays from tools (always on top)
    if (!ctx.lines.empty() || !ctx.points.empty()) {
        std::vector<DV> l, p;
        for (auto& o : ctx.lines) { l.push_back({(float)o.a.x, (float)o.a.y, (float)o.a.z, o.c.r, o.c.g, o.c.b, o.c.a, 0}); l.push_back({(float)o.b.x, (float)o.b.y, (float)o.b.z, o.c.r, o.c.g, o.c.b, o.c.a, 0}); }
        for (auto& o : ctx.points) p.push_back({(float)o.p.x, (float)o.p.y, (float)o.p.z, o.c.r, o.c.g, o.c.b, o.c.a, 0});
        drawDyn(l, GL_LINES, 2.0f, false, ctx, false);
        drawDyn(p, GL_POINTS, 9.0f, false, ctx, false);
    }
    glDisable(GL_CLIP_DISTANCE0);

    // resolve MSAA
    glBindFramebuffer(GL_READ_FRAMEBUFFER, msFbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolveFbo);
    glBlitFramebuffer(0, 0, W, H, 0, 0, W, H, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    // ID buffer (kept from the last frame that drew it when nothing can pick now)
    if (!ctx.pickPass && pickFbo) { glBindFramebuffer(GL_FRAMEBUFFER, 0); glBindVertexArray(0); glUseProgram(0); return; }
    pickRanges.clear(); nextId = 1;
    glBindFramebuffer(GL_FRAMEBUFFER, pickFbo);
    glViewport(0, 0, W, H);
    glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDisable(GL_BLEND);
    if (ctx.clip) glEnable(GL_CLIP_DISTANCE0);
    drawScene(st, cam, ctx, true, false);
    glDisable(GL_CLIP_DISTANCE0);
    glEnable(GL_BLEND);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindVertexArray(0);
    glUseProgram(0);
}

static unsigned rgbId(const unsigned char* p) { return p[0] | (p[1] << 8) | (p[2] << 16); }

Sel Renderer::pickAt(int x, int y, V3* world, int radius) {
    if (!pickFbo || x < 0 || y < 0 || x >= W || y >= H) return {};
    int x0 = std::max(0, x - radius), y0 = std::max(0, y - radius), x1 = std::min(W - 1, x + radius), y1 = std::min(H - 1, y + radius);
    int w = x1 - x0 + 1, h = y1 - y0 + 1;
    std::vector<unsigned char> px((size_t)w * h * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, pickFbo);
    glReadPixels(x0, H - 1 - y1, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    // prefer: points > edges/curves > faces, nearest to centre
    auto prio = [](PK k) { switch (k) { case PK::SkPt: case PK::Vertex: case PK::CPoint: case PK::FormVert: return 0;
        case PK::SkEnt: case PK::Edge: case PK::CAxis: case PK::FormEdge: return 1; case PK::Profile: return 3; default: return 2; } };
    Sel best; int bp = 99; double bd = 1e9;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        unsigned id = rgbId(&px[((size_t)j * w + i) * 4]);
        if (!id) continue;
        Sel s = decode(id); if (!s.valid()) continue;
        int sx = x0 + i, sy = H - 1 - (H - 1 - y1 + j);
        double d = std::hypot(sx - x, sy - y);
        int p = prio(s.kind);
        // faces only count at the exact centre region
        if (p >= 2 && d > 1.5) continue;
        if (p < bp || (p == bp && d < bd)) { bp = p; bd = d; best = s; }
    }
    if (world) depthAt(x, y, *world);
    return best;
}

bool Renderer::depthAt(int x, int y, V3& world) {
    if (!pickFbo || x < 0 || y < 0 || x >= W || y >= H) return false;
    float z = 1;
    glBindFramebuffer(GL_FRAMEBUFFER, pickFbo);
    glReadPixels(x, H - 1 - y, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &z);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (z >= 1.0f) return false;
    M4 inv = lastVP.inverse();
    double nx = 2.0 * (x + 0.5) / W - 1, ny = 1 - 2.0 * (y + 0.5) / H, nz = 2.0 * z - 1;
    world = inv.point(V3(nx, ny, nz));
    return true;
}

static std::set<Sel> regionSelect(const std::vector<unsigned char>& px, int W, int H, const std::function<bool(int, int)>& inside, bool fully,
                                  const std::function<Sel(unsigned)>& dec, RegionStats* stats = nullptr) {
    std::map<unsigned, std::pair<int, int>> cnt;   // id -> (in, out)
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        unsigned id = rgbId(&px[((size_t)y * W + x) * 4]); if (!id) continue;
        auto& c = cnt[id];
        if (inside(x, H - 1 - y)) c.first++; else c.second++;
    }
    std::set<Sel> out;
    if (stats) for (auto& kv : cnt) { Sel s = dec(kv.first); if (s.valid()) { auto& t = (*stats)[s]; t.first += kv.second.first; t.second += kv.second.second; } }
    for (auto& kv : cnt) {
        if (kv.second.first == 0) continue;
        if (fully && kv.second.second > 0) continue;
        Sel s = dec(kv.first); if (s.valid()) out.insert(s);
    }
    return out;
}

std::set<Sel> Renderer::pickRect(int x0, int y0, int x1, int y1, bool fully, RegionStats* stats) {
    if (!pickFbo) return {};
    std::vector<unsigned char> px((size_t)W * H * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, pickFbo); glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data()); glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (x0 > x1) std::swap(x0, x1); if (y0 > y1) std::swap(y0, y1);
    return regionSelect(px, W, H, [&](int x, int y) { return x >= x0 && x <= x1 && y >= y0 && y <= y1; }, fully, [&](unsigned id) { return decode(id); }, stats);
}

std::set<Sel> Renderer::pickLasso(const std::vector<float>& xy, bool fully, RegionStats* stats) {
    if (!pickFbo || xy.size() < 6) return {};
    std::vector<unsigned char> px((size_t)W * H * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, pickFbo); glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px.data()); glBindFramebuffer(GL_FRAMEBUFFER, 0);
    size_t n = xy.size() / 2;
    auto inside = [&](int x, int y) {
        bool c = false;
        for (size_t i = 0, j = n - 1; i < n; j = i++) {
            float xi = xy[2 * i], yi = xy[2 * i + 1], xj = xy[2 * j], yj = xy[2 * j + 1];
            if (((yi > y) != (yj > y)) && (x < (xj - xi) * (y - yi) / (yj - yi + 1e-9f) + xi)) c = !c;
        }
        return c;
    };
    return regionSelect(px, W, H, inside, fully, [&](unsigned id) { return decode(id); }, stats);
}

bool Renderer::readPixels(std::vector<unsigned char>& rgba) {
    if (!resolveFbo) return false;
    rgba.resize((size_t)W * H * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, resolveFbo);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    // flip vertically
    for (int y = 0; y < H / 2; y++) for (int x = 0; x < W * 4; x++) std::swap(rgba[(size_t)y * W * 4 + x], rgba[(size_t)(H - 1 - y) * W * 4 + x]);
    return true;
}

} // namespace c4d
