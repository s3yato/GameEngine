#pragma once
#include <glad/glad.h>
#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <vector>

inline std::vector<unsigned char> saveFrame(const char* path,int width,int height) {
    if(width<=0 || height<=0) throw std::runtime_error("Empty frame");
    std::vector<unsigned char> data(3*size_t(width)*height);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,data.data());
    glPixelStorei(GL_PACK_ALIGNMENT,4);
    if(auto error=glGetError()) throw std::runtime_error("OpenGL error "+std::to_string(error));
    auto [lo,hi]=std::minmax_element(data.begin(),data.end());
    if(*hi-*lo<32) throw std::runtime_error("Frame has no contrast");
    std::ofstream out(path,std::ios::binary);
    out<<"P6\n"<<width<<" "<<height<<"\n255\n";
    for(int i=height-1;i>=0;i--)
        out.write(reinterpret_cast<char*>(data.data()+3*i*width),3*width);
    out.close();
    if(!out) throw std::runtime_error("Cannot save capture");
    return data;
}
