#version 330 core
in vec3 vWorldPos;
in vec3 vWorldNormal;

uniform vec3  uCamPos;
uniform vec3  uBaseColor;
uniform float uAlpha;
uniform float uShininess;
uniform float uSpecStrength;

uniform int   uSelected;      // 1 = selected highlight, 2 = active assembly highlight, 3 = error/clash red
uniform int   uXRayMode;      // 1 = X-ray fresnel translucent mode

// 3 Interactive CAD Clipping Planes (X, Y, Z)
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
    // Interactive Cross-Section Clipping (mm coordinates)
    if (uClipXEnable == 1) {
        if ((uClipXFlip == 0 && vWorldPos.x > uClipXVal) || (uClipXFlip == 1 && vWorldPos.x < uClipXVal)) discard;
    }
    if (uClipYEnable == 1) {
        if ((uClipYFlip == 0 && vWorldPos.y > uClipYVal) || (uClipYFlip == 1 && vWorldPos.y < uClipYVal)) discard;
    }
    if (uClipZEnable == 1) {
        if ((uClipZFlip == 0 && vWorldPos.z > uClipZVal) || (uClipZFlip == 1 && vWorldPos.z < uClipZVal)) discard;
    }

    vec3 N = normalize(vWorldNormal);
    bool isBack = !gl_FrontFacing;
    if (isBack) N = -N;

    vec3 V = normalize(uCamPos - vWorldPos);

    // 3-Point Technical CAD Studio Lighting (Z-Up)
    vec3 L1 = normalize(vec3(0.55, -0.65, 0.90)); // Warm front-right key light
    vec3 L2 = normalize(vec3(-0.75, 0.45, 0.55)); // Cool left-rear fill light
    vec3 L3 = normalize(vec3(0.10, 0.85, 0.30));  // Rear rim light

    float diff1 = max(dot(N, L1), 0.0);
    float diff2 = max(dot(N, L2), 0.0);
    float diff3 = max(dot(N, L3), 0.0);

    vec3 H1 = normalize(L1 + V);
    float spec1 = pow(max(dot(N, H1), 0.0), max(uShininess, 4.0)) * uSpecStrength;

    // Subtle tabletop ambient occlusion near Z=0 for grounded CAD depth perception
    float groundAO = mix(0.76, 1.0, smoothstep(0.0, 38.0, vWorldPos.z));

    // Hemisphere ambient
    vec3 ambient = mix(vec3(0.28, 0.30, 0.34), vec3(0.42, 0.45, 0.50), N.z * 0.5 + 0.5);

    vec3 baseCol = uBaseColor;
    // Slightly darken interior cut-section backfaces so wall thickness pops clearly!
    if (isBack) {
        baseCol = mix(baseCol * 0.68, vec3(0.25, 0.32, 0.42), 0.25);
    }

    vec3 lit = baseCol * (ambient + diff1 * vec3(0.68, 0.67, 0.64) + diff2 * vec3(0.24, 0.27, 0.32) + diff3 * vec3(0.14, 0.15, 0.17))
             + vec3(spec1);
    lit *= groundAO;

    float outAlpha = uAlpha;

    if (uXRayMode == 1) {
        float fres = pow(1.0 - max(dot(N, V), 0.0), 2.1);
        lit = mix(baseCol * 0.65, vec3(0.55, 0.88, 1.0), fres * 0.75);
        outAlpha = clamp(0.14 + fres * 0.55, 0.12, 0.75);
    }

    if (uSelected == 1) {
        lit = mix(lit, vec3(0.15, 0.62, 1.0), 0.36);
    } else if (uSelected == 2) {
        lit = mix(lit, vec3(0.16, 0.86, 0.36), 0.38);
    } else if (uSelected == 3) {
        lit = mix(lit, vec3(0.98, 0.18, 0.18), 0.52);
    }

    // Mild gamma polish for crisp technical colors
    FragColor = vec4(clamp(lit, 0.0, 1.0), outAlpha);
}
