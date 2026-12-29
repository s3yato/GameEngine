#include <atlas/graphics/Shader.hpp>

#include <glad/glad.h>
#include <algorithm>
#include <stdexcept>
#include <fstream>
#include <filesystem>
#include <sstream>
#include <string>
namespace atlas
{
    namespace {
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

    // Driver logs include all errors in the expanded shader and can easily
    // exceed a fixed buffer. GL_INFO_LOG_LENGTH includes the trailing NUL.
    std::string driverLog(GLuint object, bool program) {
        GLint size=0;
        (program?glGetProgramiv:glGetShaderiv)(object,GL_INFO_LOG_LENGTH,&size);
        if(size<=1) return "Driver returned no diagnostic.";
        std::string result(size,'\0');
        GLsizei written=0;
        (program?glGetProgramInfoLog:glGetShaderInfoLog)(object,size,&written,result.data());
        result.resize(std::clamp(written,0,size));
        return result;
    }

    struct Stage {
        GLuint id;
        explicit Stage(GLenum type):id(glCreateShader(type)) {
            if(!id) throw std::runtime_error("Cannot allocate shader stage");
        }
        Stage(const Stage&)=delete;
        Stage& operator=(const Stage&)=delete;
        ~Stage() { glDeleteShader(id); }

        void compile(const std::string& source,const std::string& label) const {
            auto* code=source.c_str();
            glShaderSource(id,1,&code,nullptr);
            glCompileShader(id);
            GLint ok=0;
            glGetShaderiv(id,GL_COMPILE_STATUS,&ok);
            if(!ok) throw std::runtime_error("Shader compilation failed in "+label+"\n"+driverLog(id,false));
        }
    };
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

        const auto label=fragmentPath+(variant.empty()?"":" ["+variant+"]");
        Stage vertex(GL_VERTEX_SHADER);
        vertex.compile(vertexSource,vertexPath);
        Stage fragment(GL_FRAGMENT_SHADER);
        fragment.compile(fragmentSource,label);

        m_program=glCreateProgram();
        if(!m_program) throw std::runtime_error("Cannot allocate program for "+label);
        glAttachShader(m_program,vertex.id);
        glAttachShader(m_program,fragment.id);
        glLinkProgram(m_program);
        GLint ok=0;
        glGetProgramiv(m_program,GL_LINK_STATUS,&ok);
        if(!ok) {
            try {
                throw std::runtime_error("Shader link failed for "+vertexPath+" and "+label+"\n"+driverLog(m_program,true));
            } catch(...) {
                glDeleteProgram(m_program);
                throw;
            }
        }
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
