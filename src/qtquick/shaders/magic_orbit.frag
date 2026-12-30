#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float phase;
    float glowIntensity;
};

float ring(float radius, float target, float width)
{
    return 1.0 - smoothstep(width, width * 3.2, abs(radius - target));
}

float arc(float angle, float center, float halfWidth)
{
    float distance = abs(atan(sin(angle - center), cos(angle - center)));
    return 1.0 - smoothstep(halfWidth, halfWidth + 0.14, distance);
}

void main()
{
    vec2 p = (qt_TexCoord0 - vec2(0.5)) * 2.0;
    // Project the orbit as a tilted ellipse so it reads as a ring around a
    // three-dimensional core instead of a flat circular HUD.
    float tilt = -0.28;
    vec2 projected = vec2(cos(tilt) * p.x - sin(tilt) * p.y,
                          sin(tilt) * p.x + cos(tilt) * p.y);
    projected.y /= 0.68;
    float radius = length(projected);
    float angle = atan(projected.y, projected.x);

    float orbit = 0.79 + 0.014 * sin(angle * 2.0 + phase);
    float line = ring(radius, orbit, 0.006);
    float trail = arc(angle, phase - 0.4, 0.64);
    float travelingHead = exp(-pow(abs(atan(sin(angle - phase), cos(angle - phase))) * 5.0, 2.0));

    float secondTilt = 0.58;
    vec2 secondOrbit = vec2(cos(secondTilt) * p.x - sin(secondTilt) * p.y,
                            sin(secondTilt) * p.x + cos(secondTilt) * p.y);
    secondOrbit.y /= 0.54;
    float secondRadius = length(secondOrbit);
    float secondAngle = atan(secondOrbit.y, secondOrbit.x);
    float secondLine = ring(secondRadius, 0.96 + 0.01 * sin(secondAngle - phase * 0.72), 0.0045);
    float secondTrail = arc(secondAngle, -phase * 0.72 + 1.9, 0.42);

    vec3 cyan = vec3(0.28, 0.90, 1.0);
    vec3 lavender = vec3(0.72, 0.43, 1.0);
    vec3 rose = vec3(1.0, 0.48, 0.82);
    vec3 colorA = mix(cyan, lavender, 0.5 + 0.5 * sin(angle * 2.0 + phase));
    float glow = exp(-abs(radius - 0.79) * 17.0) * trail * 0.18;
    float secondGlow = exp(-abs(secondRadius - 0.96) * 20.0) * secondTrail * 0.13;
    float alpha = line * (0.23 + 0.40 * trail + 0.26 * travelingHead) + glow;
    alpha += secondLine * (0.16 + 0.34 * secondTrail) + secondGlow;
    colorA = mix(colorA, rose, secondLine * 0.58);

    for (int i = 0; i < 6; ++i) {
        float index = float(i);
        float theta = index * 2.39996323 + phase * (i % 2 == 0 ? 0.62 : -0.48);
        float orbitRadius = 0.78 + 0.12 * mod(index, 2.0);
        vec2 mote = vec2(cos(theta), sin(theta)) * orbitRadius;
        float distanceToMote = length(p - mote);
        float twinkle = 0.55 + 0.45 * sin(phase * 2.7 + index * 1.71);
        float particle = exp(-distanceToMote * 92.0) * twinkle;
        alpha += particle * 0.42;
        colorA += mix(cyan, lavender, mod(index, 2.0)) * particle * 0.26;
    }

    alpha = clamp(alpha * glowIntensity, 0.0, 0.84);
    fragColor = vec4(colorA * alpha, alpha) * qt_Opacity;
}
