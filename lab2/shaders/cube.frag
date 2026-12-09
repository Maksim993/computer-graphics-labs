#version 450
layout(set = 0, binding = 0) uniform Scene {
    mat4 viewProjection;
    vec4 cameraPosition;
    vec4 ambient;
    vec4 directionalDirection;
    vec4 directionalColor;
    ivec4 lightCounts;
} scene;
struct PointLight { vec4 position; vec4 colorAndIntensity; };
layout(std430, set = 0, binding = 1) readonly buffer PointLights {
    PointLight lights[];
} points;
struct SpotLight {
    vec4 position;
    vec4 directionAndInnerCos;
    vec4 colorAndIntensity;
    vec4 outerCos;
};
layout(std430, set = 0, binding = 2) readonly buffer SpotLights {
    SpotLight lights[];
} spots;
layout(set = 1, binding = 0) uniform Model {
    mat4 transform;
    mat4 normalTransform;
    vec4 albedoAndShininess;
    vec4 specularColor;
} modelData;
layout(location = 0) in vec3 worldPosition;
layout(location = 1) in vec3 worldNormal;
layout(location = 2) in vec3 vertexColor;
layout(location = 0) out vec4 outColor;
vec3 blinnPhong(vec3 lightDirection, vec3 radiance, vec3 normal,
                vec3 viewDirection, vec3 diffuseColor) {
    float diffuse = max(dot(normal, lightDirection), 0.0);
    vec3 halfway = normalize(lightDirection + viewDirection);
    float specular = diffuse > 0.0
        ? pow(max(dot(normal, halfway), 0.0), modelData.albedoAndShininess.w)
        : 0.0;
    return radiance * (diffuseColor * diffuse + modelData.specularColor.rgb * specular);
}
void main() {
    vec3 normal = normalize(worldNormal);
    vec3 viewDirection = normalize(scene.cameraPosition.xyz - worldPosition);
    vec3 diffuseColor = vertexColor * modelData.albedoAndShininess.rgb;
    vec3 result = scene.ambient.rgb * diffuseColor;
    vec3 directional = normalize(-scene.directionalDirection.xyz);
    result += blinnPhong(directional,
        scene.directionalColor.rgb * scene.directionalColor.w,
        normal, viewDirection, diffuseColor);
    for (int i = 0; i < scene.lightCounts.x; ++i) {
        vec3 delta = points.lights[i].position.xyz - worldPosition;
        float distanceSquared = max(dot(delta, delta), 0.01);
        vec3 radiance = points.lights[i].colorAndIntensity.rgb
            * points.lights[i].colorAndIntensity.w / distanceSquared;
        result += blinnPhong(normalize(delta), radiance,
            normal, viewDirection, diffuseColor);
    }
    for (int i = 0; i < scene.lightCounts.y; ++i) {
        vec3 delta = spots.lights[i].position.xyz - worldPosition;
        float distanceSquared = max(dot(delta, delta), 0.01);
        vec3 fromLight = -normalize(delta);
        float angleCos = dot(fromLight, normalize(spots.lights[i].directionAndInnerCos.xyz));
        float outer = spots.lights[i].outerCos.x;
        float inner = spots.lights[i].directionAndInnerCos.w;
        float cone = clamp((angleCos - outer) / max(inner - outer, 0.0001), 0.0, 1.0);
        cone = cone * cone * (3.0 - 2.0 * cone);
        vec3 radiance = spots.lights[i].colorAndIntensity.rgb
            * spots.lights[i].colorAndIntensity.w * cone / distanceSquared;
        result += blinnPhong(normalize(delta), radiance,
            normal, viewDirection, diffuseColor);
    }
    outColor = vec4(result, 1.0);
}
