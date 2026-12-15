#pragma once
#include <GL/glew.h>
#include <glm/glm.hpp>
#include <string>

namespace sim {

class Shader {
public:
    Shader() = default;
    ~Shader();
    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;
    Shader(Shader&& o) noexcept;
    Shader& operator=(Shader&& o) noexcept;

    bool loadFiles(const std::string& vertPath, const std::string& fragPath, std::string& errOut);
    void use() const { glUseProgram(prog_); }
    GLuint id() const { return prog_; }

    void setInt(const char* name, int v) const;
    void setFloat(const char* name, float v) const;
    void setVec3(const char* name, const glm::vec3& v) const;
    void setVec4(const char* name, const glm::vec4& v) const;
    void setMat3(const char* name, const glm::mat3& m) const;
    void setMat4(const char* name, const glm::mat4& m) const;

private:
    GLuint prog_ = 0;
};

} // namespace sim
