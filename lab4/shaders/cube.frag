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
layout(set = 0, binding = 3) uniform sampler2DShadow shadowMap;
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
layout(set = 1, binding = 1) uniform sampler2D albedoMap;
layout(set = 1, binding = 2) uniform sampler2D specularMap;
layout(set = 1, binding = 3) uniform sampler2D emissiveMap;
layout(push_constant) uniform Effect {
    int enabled;
    float time;
    float strength;
    float speed;
} effect;
layout(location = 0) in vec3 worldPosition;
layout(location = 1) in vec3 worldNormal;
layout(location = 2) in vec2 uv;
layout(location = 0) out vec4 outColor;
vec3 blinnPhong(vec3 lightDirection, vec3 radiance, vec3 normal,
                vec3 viewDirection, vec3 diffuseColor, float specularMask) {
    float diffuse = max(dot(normal, lightDirection), 0.0);
    vec3 halfway = normalize(lightDirection + viewDirection);
    float specular = diffuse > 0.0
        ? pow(max(dot(normal, halfway), 0.0), modelData.albedoAndShininess.w)
        : 0.0;
    return radiance * (diffuseColor * diffuse + modelData.specularColor.rgb * specular * specularMask);
}
void main() {
    vec3 normal = normalize(worldNormal);
    vec3 viewDirection = normalize(scene.cameraPosition.xyz - worldPosition);
    vec3 texel = texture(albedoMap, uv).rgb;
    if (effect.enabled != 0) {
        vec2 wave = vec2(sin(uv.y * 18.0 + effect.time * effect.speed),
                         cos(uv.x * 18.0 + effect.time * effect.speed)) * effect.strength;
        vec3 second = texture(albedoMap, uv * 2.0 + wave).rgb;
        texel = mix(texel, second, 0.45) *
                (0.75 + 0.25 * sin(effect.time * effect.speed + uv.x * 12.0));
    }
    vec3 diffuseColor = texel * modelData.albedoAndShininess.rgb;
    float specularMask = texture(specularMap, uv).r;
    vec3 result = scene.ambient.rgb * diffuseColor;
    vec3 directional = normalize(-scene.directionalDirection.xyz);
    vec4 lightClip = scene.lightViewProjection * vec4(worldPosition, 1.0);
    vec3 lightPosition = lightClip.xyz / lightClip.w;
    vec2 shadowUV = lightPosition.xy * 0.5 + 0.5;
    float visibility = 1.0;
    if (scene.shadowSettings.x > 0.5 && lightPosition.z > 0.0 && lightPosition.z < 1.0 &&
        all(greaterThanEqual(shadowUV, vec2(0.0))) && all(lessThanEqual(shadowUV, vec2(1.0)))) {
        visibility = texture(shadowMap, vec3(shadowUV, lightPosition.z));
    }
    result += visibility * blinnPhong(directional,
        scene.directionalColor.rgb * scene.directionalColor.w,
        normal, viewDirection, diffuseColor, specularMask);
    for (int i = 0; i < scene.lightCounts.x; ++i) {
        vec3 delta = points.lights[i].position.xyz - worldPosition;
        float distanceSquared = max(dot(delta, delta), 0.01);
        vec3 radiance = points.lights[i].colorAndIntensity.rgb
            * points.lights[i].colorAndIntensity.w / distanceSquared;
        result += blinnPhong(normalize(delta), radiance,
            normal, viewDirection, diffuseColor, specularMask);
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
            normal, viewDirection, diffuseColor, specularMask);
    }
    result += texture(emissiveMap, uv).rgb;
    outColor = vec4(result, 1.0);
}
