#pragma once

#include <string>
#include <map>
#include <glad/glad.h>
#include <atlas/Math/Matrix4.hpp>

namespace atlas
{
    class Shader
    {
        public:
            Shader(
                const std::string& vertexPath,
                const std::string& fragmentPath,
                const std::string& variant = {}
            );

            ~Shader();
            Shader(const Shader&) = delete;
            Shader& operator=(const Shader&) = delete;
            GLint location(const char* name) const;

            void use();
            void changeColor(float r, float g, float b, float a);
            void setMat4(const std::string& name, const Matrix4& matrix);
        private:
            unsigned int m_program;
            mutable std::map<std::string,GLint,std::less<>> locations;
    };
}