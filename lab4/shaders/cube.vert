#version 450
layout(set = 0, binding = 0) uniform Scene {
    mat4 viewProjection;
    vec4 cameraPosition;
    vec4 ambient;
    vec4 directionalDirection;
    vec4 directionalColor;
    ivec4 lightCounts;
    mat4 lightViewProjection;
    vec4 shadowSettings;
} scene;
layout(set = 1, binding = 0) uniform Model {
    mat4 transform;
    mat4 normalTransform;
    vec4 albedoAndShininess;
    vec4 specularColor;
} modelData;
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 0) out vec3 worldPosition;
layout(location = 1) out vec3 worldNormal;
layout(location = 2) out vec2 uv;
void main() {
    vec4 world = modelData.transform * vec4(inPosition, 1.0);
    worldPosition = world.xyz;
    worldNormal = normalize(mat3(modelData.normalTransform) * inNormal);
    uv = inUV;
    gl_Position = scene.viewProjection * world;
}
