#include <atlas/graphics/Texture.hpp>
#include <stb_image.h>
#include <stdexcept>
#include <memory>
#include <algorithm>
#include <string_view>
#include <cmath>
#include <glad/glad.h>

#include <iostream>
#include <filesystem>

namespace atlas
{
    Texture::Texture(const std::string& path)
    {

        if (glGetString(GL_VERSION) == nullptr)
        {
            throw std::runtime_error(
                "OpenGL context is not active while creating Texture"
            );
        }
        stbi_set_flip_vertically_on_load(true);
        if(stbi_is_hdr(path.c_str())) {
            std::unique_ptr<float, decltype(&stbi_image_free)> pixels(
                stbi_loadf(path.c_str(),&m_width,&m_height,&m_channels,3),stbi_image_free);
            if(!pixels) throw std::runtime_error("Cannot decode HDR texture: "+path);
            glGenTextures(1,&m_id);
            if(!m_id) throw std::runtime_error("Cannot create HDR texture");
            bind();
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGB16F,m_width,m_height,0,GL_RGB,GL_FLOAT,pixels.get());
            glGenerateMipmap(GL_TEXTURE_2D);
            return;
        }
        unsigned char* data = stbi_load(
            path.c_str(),
            &m_width,
            &m_height,
            &m_channels,
            STBI_rgb_alpha
        );

        if (!data)
        {
            throw std::runtime_error(
                "Failed to load texture: " + path
            );
        }

        std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels(data, stbi_image_free);
        upload(pixels.get());
    }

    Texture::Texture(const unsigned char* encoded,int length) {
        stbi_set_flip_vertically_on_load(true);
        auto data=stbi_load_from_memory(encoded,length,&m_width,&m_height,&m_channels,4);
        if(!data) throw std::runtime_error("Cannot decode embedded texture");
        std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels(data, stbi_image_free);
        upload(pixels.get());
    }

    Texture::Texture(const std::string& rgb,const std::string& data,int channel) {
        if(channel<0 || channel>3) throw std::invalid_argument("Invalid data channel");
        stbi_set_flip_vertically_on_load(true);
        using Pixels=std::unique_ptr<unsigned char,decltype(&stbi_image_free)>;
        Pixels color(stbi_load(rgb.c_str(),&m_width,&m_height,&m_channels,4),stbi_image_free);
        if(!color) throw std::runtime_error("Cannot decode RGB map: "+rgb);
        int w,h,n;
        Pixels scalar(stbi_load(data.c_str(),&w,&h,&n,4),stbi_image_free);
        if(!scalar || w!=m_width || h!=m_height || channel>=n)
            throw std::runtime_error("Incompatible data map: "+data);
        for(size_t i=0;i<size_t(w)*h*4;i+=4) color.get()[i+3]=scalar.get()[i+channel];
        m_channels=4;
        upload(color.get());
    }

    Texture::Texture(int width, int height, std::span<const unsigned char> rgba,bool mipmaps)
        :m_mipmaps(mipmaps),m_width(width),m_height(height),m_channels(4) {
        if(width<=0 || height<=0 || rgba.size()!=size_t(width)*height*4)
            throw std::invalid_argument("Invalid RGBA dimensions");
        upload(rgba.data());
    }

    void Texture::upload(const unsigned char* data) {
        glGenTextures(1, &m_id);

        if (m_id == 0)
        {
            throw std::runtime_error("Failed to create OpenGL texture");
        }
        glBindTexture(GL_TEXTURE_2D, m_id);

        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, m_mipmaps?GL_LINEAR_MIPMAP_LINEAR:GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

        glTexImage2D(
            GL_TEXTURE_2D,
            0,
            GL_RGBA,
            m_width,
            m_height,
            0,
            GL_RGBA,
            GL_UNSIGNED_BYTE,
            data
        );

        if(m_mipmaps) glGenerateMipmap(GL_TEXTURE_2D);
    }

    void Texture::updateRegion(int x,int y,int w,int h,std::span<const unsigned char> rgba) const {
        if(w<=0 || h<=0 || x<0 || y<0 || x>m_width-w || y>m_height-h || rgba.size()!=size_t(w)*h*4)
            throw std::invalid_argument("Invalid texture update rectangle");
        bind();
        glTexSubImage2D(GL_TEXTURE_2D,0,x,y,w,h,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
        if(m_mipmaps) glGenerateMipmap(GL_TEXTURE_2D);
    }

    float Texture::anisotropy(float ratio) const {
        if(!std::isfinite(ratio)) throw std::invalid_argument("Invalid anisotropy");
        // Query the current context only when configuring a new material.
        GLint count=0;
        glGetIntegerv(GL_NUM_EXTENSIONS,&count);
        for(int i=0;i<count;i++) {
            std::string_view ext(reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS,i)));
            if(ext!="GL_EXT_texture_filter_anisotropic" && ext!="GL_ARB_texture_filter_anisotropic") continue;
            constexpr GLenum maxRatio=0x84ff, textureRatio=0x84fe;
            GLfloat limit=1;
            glGetFloatv(maxRatio,&limit);
            bind();
            ratio=std::clamp(ratio,1.f,limit);
            glTexParameterf(GL_TEXTURE_2D,textureRatio,ratio);
            return ratio;
        }
        return 1;
    }

    void Texture::repeat() const {
        bind();
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
    }

    Texture::~Texture() { glDeleteTextures(1, &m_id); }

	void Texture::bind() const
	{
		glBindTexture(GL_TEXTURE_2D, m_id);
	}
}
