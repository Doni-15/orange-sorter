#version 330 core
in vec4 vColor;
in vec3 vWorldPos;

uniform int   uUseUniformColor;
uniform vec4  uUniformColor;
uniform int   uRespectClip;
uniform int   uClipXEnable;
uniform float uClipXVal;
uniform int   uClipXFlip;
uniform int   uClipYEnable;
uniform float uClipYVal;
uniform int   uClipYFlip;
uniform int   uClipZEnable;
uniform float uClipZVal;
uniform int   uClipZFlip;

out vec4 FragColor;

void main() {
    if (uRespectClip == 1) {
        if (uClipXEnable == 1 && ((uClipXFlip == 0 && vWorldPos.x > uClipXVal) || (uClipXFlip == 1 && vWorldPos.x < uClipXVal))) discard;
        if (uClipYEnable == 1 && ((uClipYFlip == 0 && vWorldPos.y > uClipYVal) || (uClipYFlip == 1 && vWorldPos.y < uClipYVal))) discard;
        if (uClipZEnable == 1 && ((uClipZFlip == 0 && vWorldPos.z > uClipZVal) || (uClipZFlip == 1 && vWorldPos.z < uClipZVal))) discard;
    }
    FragColor = (uUseUniformColor == 1) ? uUniformColor : vColor;
}
