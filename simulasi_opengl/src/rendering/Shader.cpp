#include "rendering/Shader.hpp"
#include <glm/gtc/type_ptr.hpp>
#include <fstream>
#include <sstream>

namespace sim {

Shader::~Shader() {
    if (prog_) glDeleteProgram(prog_);
}
Shader::Shader(Shader&& o) noexcept : prog_(o.prog_) { o.prog_ = 0; }
Shader& Shader::operator=(Shader&& o) noexcept {
    if (this != &o) {
        if (prog_) glDeleteProgram(prog_);
        prog_ = o.prog_;
        o.prog_ = 0;
    }
    return *this;
}

static bool compileStage(GLenum type, const std::string& src, GLuint& outId, std::string& errOut) {
    outId = glCreateShader(type);
    const char* c = src.c_str();
    glShaderSource(outId, 1, &c, nullptr);
    glCompileShader(outId);
    GLint ok = 0;
    glGetShaderiv(outId, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[1024];
        glGetShaderInfoLog(outId, sizeof(buf), nullptr, buf);
        errOut = buf;
        glDeleteShader(outId);
        outId = 0;
        return false;
    }
    return true;
}

bool Shader::loadFiles(const std::string& vertPath, const std::string& fragPath, std::string& errOut) {
    std::ifstream vf(vertPath), ff(fragPath);
    if (!vf.is_open() || !ff.is_open()) {
        errOut = "Cannot open shader files: " + vertPath + " / " + fragPath;
        return false;
    }
    std::stringstream vs, fs;
    vs << vf.rdbuf();
    fs << ff.rdbuf();

    GLuint vid = 0, fid = 0;
    if (!compileStage(GL_VERTEX_SHADER, vs.str(), vid, errOut)) return false;
    if (!compileStage(GL_FRAGMENT_SHADER, fs.str(), fid, errOut)) {
        glDeleteShader(vid);
        return false;
    }

    GLuint p = glCreateProgram();
    glAttachShader(p, vid);
    glAttachShader(p, fid);
    glLinkProgram(p);
    glDeleteShader(vid);
    glDeleteShader(fid);

    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char buf[1024];
        glGetProgramInfoLog(p, sizeof(buf), nullptr, buf);
        errOut = buf;
        glDeleteProgram(p);
        return false;
    }
    if (prog_) glDeleteProgram(prog_);
    prog_ = p;
    return true;
}

void Shader::setInt(const char* n, int v) const { glUniform1i(glGetUniformLocation(prog_, n), v); }
void Shader::setFloat(const char* n, float v) const { glUniform1f(glGetUniformLocation(prog_, n), v); }
void Shader::setVec3(const char* n, const glm::vec3& v) const { glUniform3fv(glGetUniformLocation(prog_, n), 1, glm::value_ptr(v)); }
void Shader::setVec4(const char* n, const glm::vec4& v) const { glUniform4fv(glGetUniformLocation(prog_, n), 1, glm::value_ptr(v)); }
void Shader::setMat3(const char* n, const glm::mat3& m) const { glUniformMatrix3fv(glGetUniformLocation(prog_, n), 1, GL_FALSE, glm::value_ptr(m)); }
void Shader::setMat4(const char* n, const glm::mat4& m) const { glUniformMatrix4fv(glGetUniformLocation(prog_, n), 1, GL_FALSE, glm::value_ptr(m)); }

} // namespace sim
