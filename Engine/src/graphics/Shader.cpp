#include <atlas/graphics/Shader.hpp>

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <stdexcept>
#include <fstream>
#include <filesystem>
#include <sstream>
#include <string>
namespace atlas
{
    std::string readShaderFile(const std::string& path)
    {
        std::ifstream file(path);

        if (!file.is_open()) {
            throw std::runtime_error(
                "Failed to open shader file: " + path
            );
        }

        std::stringstream buffer;
        // One level of local includes so shadow and colour passes share deformation code.
        for (std::string line; std::getline(file, line);) {
            if (line.starts_with("#include \"") && line.ends_with('"')) {
                auto name = line.substr(10, line.size() - 11);
                auto source = std::filesystem::path(path).parent_path() / name;
                std::ifstream include(source);
                if (!include) throw std::runtime_error("Missing shader include: " + source.string());
                buffer << include.rdbuf() << '\n';
            } else buffer << line << '\n';
        }

        return buffer.str();
    }

    Shader::Shader(
        const std::string& vertexPath,
        const std::string& fragmentPath,
        const std::string& variant
    )
    {
        const std::string vertexSource = readShaderFile(vertexPath);
        std::string fragmentSource = readShaderFile(fragmentPath);
        if(!variant.empty()) {
            auto line=fragmentSource.find('\n');
            if(!fragmentSource.starts_with("#version ") || line==std::string::npos ||
               variant.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789")!=std::string::npos)
                throw std::invalid_argument("Invalid fragment shader variant or missing #version");
            fragmentSource.insert(line+1,"#define "+variant+" 1\n");
        }

        GLuint vertexShader = glCreateShader(GL_VERTEX_SHADER);

        const char* vertexCode = vertexSource.c_str();

        glShaderSource(
            vertexShader, 
            1,
            &vertexCode,
            nullptr
        );

        glCompileShader(vertexShader);

        GLint success;
        glGetShaderiv(
            vertexShader,
            GL_COMPILE_STATUS,
            &success
        );

        if (!success)
        {
            char infoLog[512];

            glGetShaderInfoLog(
                vertexShader,
                512,
                nullptr,
                infoLog
            );

            glDeleteShader(vertexShader);

            throw std::runtime_error(
                std::string("Vertex shader compilation failed:\n") +
                infoLog
            );
        }

        // -------------------------
        // Fragment Shader
        // -------------------------

        GLuint fragmentShader = glCreateShader(GL_FRAGMENT_SHADER);

        const char* fragmentCode = fragmentSource.c_str();

        glShaderSource(
            fragmentShader,
            1,
            &fragmentCode,
            nullptr
        );

        glCompileShader(fragmentShader);

        glGetShaderiv(
            fragmentShader,
            GL_COMPILE_STATUS,
            &success
        );

        if (!success)
        {
            char infoLog[512];

            glGetShaderInfoLog(
                fragmentShader,
                512,
                nullptr,
                infoLog
            );

            glDeleteShader(vertexShader);
            glDeleteShader(fragmentShader);

            throw std::runtime_error(
                std::string("Fragment shader compilation failed:\n") +
                infoLog
            );
        }

        // -------------------------
        // Shader Program
        // -------------------------

        m_program = glCreateProgram();

        glAttachShader(m_program, vertexShader);
        glAttachShader(m_program, fragmentShader);

        glLinkProgram(m_program);

        glGetProgramiv(
            m_program,
            GL_LINK_STATUS,
            &success
        );

        if (!success)
        {
            char infoLog[512];

            glGetProgramInfoLog(
                m_program,
                512,
                nullptr,
                infoLog
            );

            glDeleteShader(vertexShader);
            glDeleteShader(fragmentShader);
            glDeleteProgram(m_program);

            throw std::runtime_error(
                std::string("Shader program linking failed:\n") +
                infoLog
            );
        }

        // После linking отдельные shaders больше не нужны
        glDeleteShader(vertexShader);
        glDeleteShader(fragmentShader);
    }

    Shader::~Shader()
    {
        glDeleteProgram(m_program);
    }

    GLint Shader::location(const char* name) const {
        // Uniform locations are stable for the lifetime of a linked program.
        auto found=locations.find(name);
        if(found!=locations.end()) return found->second;
        return locations.emplace(name,glGetUniformLocation(m_program,name)).first->second;
    }

    void Shader::use()
    {
        glUseProgram(m_program);
    }

    void Shader::changeColor(float r, float g, float b, float a)
    {  
        int vertexColorLocation = location("ourColor");
        glUniform4f(vertexColorLocation, r, g, b, a);

    }

    void Shader::setMat4(const std::string& name, const Matrix4& matrix)
    {
        GLint slot = location(name.c_str());
		glUniformMatrix4fv(slot, 1,
			GL_FALSE,
			matrix.data()
		);
    }
}