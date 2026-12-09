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
void main() {
    gl_Position = scene.lightViewProjection * modelData.transform * vec4(inPosition, 1.0);
}
