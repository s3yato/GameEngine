#include <atlas/graphics/Shader.hpp>
#include <cstring>
#include <iostream>
#include <stdexcept>

// Exercise the GLAD dispatch table in this process only. No driver required.
namespace {
enum class Fail { vertex,fragment,link,none };
Fail fail;
const std::string logText=std::string(1200,'x')+" final diagnostic";
int stages=0,programs=0;
bool hasVariant=false;
GLuint APIENTRY create(GLenum type) { ++stages; return type; }
void APIENTRY destroy(GLuint) { --stages; }
GLuint APIENTRY program() { ++programs; return 42; }
void APIENTRY release(GLuint) { --programs; }
void APIENTRY nop(GLuint) {}
void APIENTRY attach(GLuint,GLuint) {}
void APIENTRY source(GLuint id,GLsizei,const GLchar* const* code,const GLint*) {
    if(id==GL_FRAGMENT_SHADER)
        hasVariant=std::strstr(*code,"\n#define FIBER_PASS 1\n")!=nullptr;
}
void APIENTRY query(GLuint id,GLenum key,GLint* out) {
    if(key==GL_INFO_LOG_LENGTH) { *out=GLint(logText.size()+1); return; }
    *out=!((id==GL_VERTEX_SHADER && fail==Fail::vertex) ||
           (id==GL_FRAGMENT_SHADER && fail==Fail::fragment) ||
           (id==42 && fail==Fail::link));
}
void APIENTRY report(GLuint,GLsizei size,GLsizei* written,GLchar* out) {
    if(size<=GLsizei(logText.size()) || !written) throw std::runtime_error("Short diagnostic buffer");
    std::memcpy(out,logText.c_str(),logText.size()+1);
    *written=GLsizei(logText.size());
}
}
int main(int argc,char** argv) {
    if(argc!=2) return 1;
    glCreateShader=create; glDeleteShader=destroy; glShaderSource=source;
    glGetShaderiv=query; glGetShaderInfoLog=report; glCompileShader=nop;
    glCreateProgram=program; glDeleteProgram=release; glAttachShader=attach;
    glGetProgramiv=query; glGetProgramInfoLog=report; glLinkProgram=nop;
    const std::string folder=argv[1];
    for(auto mode:{Fail::vertex,Fail::fragment,Fail::link,Fail::none}) {
        fail=mode;
        hasVariant=false;
        try {
            atlas::Shader shader(folder+"/lit.vert",folder+"/lit.frag","FIBER_PASS");
            if(mode!=Fail::none || stages!=0 || programs!=1) return 2;
        } catch(const std::runtime_error& ex) {
            std::string msg=ex.what();
            if(mode==Fail::none || !msg.ends_with(logText) ||
               msg.find(mode==Fail::vertex?"lit.vert":"lit.frag [FIBER_PASS]")==std::string::npos) {
                std::cerr<<msg<<'\n';
                return 3;
            }
        }
        if(stages || programs || (mode!=Fail::vertex && !hasVariant)) return 4;
    }
}
