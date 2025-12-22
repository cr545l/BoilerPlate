$input v_normal, v_texcoord0, v_color0

#include <bgfx_shader.sh>

uniform vec4 u_color;
uniform vec4 u_params; // x: useTexture, y: useLighting

SAMPLER2D(s_texColor, 0);

void main()
{
    vec4 color = v_color0 * u_color;

    if (u_params.x > 0.5)
    {
        color = color * texture2D(s_texColor, v_texcoord0);
    }

    if (u_params.y > 0.5)
    {
        vec3 lightDir = normalize(vec3(0.5, 1.0, 0.3));
        vec3 normal = normalize(v_normal);
        float ndotl = max(dot(normal, lightDir), 0.0);
        float ambient = 0.3;
        color.rgb = color.rgb * (ambient + ndotl * (1.0 - ambient));
    }

    gl_FragColor = color;
}
