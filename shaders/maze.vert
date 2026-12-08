#version 450
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in float material;
layout(push_constant) uniform Frame { mat4 viewProjection; vec4 eye; } frame;
layout(location=0) out vec3 worldPosition;
layout(location=1) out vec3 worldNormal;
layout(location=2) flat out float surface;
void main() {
    worldPosition=position;
    worldNormal=normal;
    surface=material;
    gl_Position=frame.viewProjection*vec4(position,1.0);
}
