#pragma once
#include <string>
#include <span>

namespace atlas
{
	class Texture
	{
	public:
		explicit Texture(const std::string& path);
		Texture(const unsigned char* encoded,int length);
        // Pack a linear data channel into the unused alpha of an RGB map.
        Texture(const std::string& rgb,const std::string& data,int channel);
        Texture(int width, int height, std::span<const unsigned char> rgba, bool mipmaps=true);
        void updateRegion(int x,int y,int width,int height,std::span<const unsigned char> rgba) const;
        ~Texture();

		Texture(const Texture&) = delete;
		Texture& operator=(const Texture&) = delete;

		void bind() const;
        void repeat() const;
        float anisotropy(float ratio=4) const; // returns supported, clamped value

		int width() const { return m_width; }
		int height() const { return m_height; }

	private:
		void upload(const unsigned char* data);
        bool m_mipmaps=true;
        unsigned int m_id = 0;
		int m_width = 0;
		int m_height = 0;
		int m_channels = 0;
	};
}