/* === 02_program.inc -- part of tgfx_gl.c (SINGLE TRANSLATION UNIT). ===
 * Shader compilation, the native GLSL program (build_program), tgfx_init and tgfx_shutdown.
 * Not a header; the include order in the host file is load-bearing. */
static GLuint compile(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024]; glGetShaderInfoLog(s, sizeof log, NULL, log);
        fprintf(stderr, "[tgfx_gl] shader compile failed: %s\n", log);
        glDeleteShader(s); return 0;
    }
    return s;
}

static void fx_gl_init(GLuint p);   /* gl/09_fx.inc */
static GLuint build_program(void) {
    /* Vertex stage: when the material is LIT, a_color.rgb holds the N64 normal (int8, [-128,127])
     * and the engine-supplied light coefficients are dotted against it; otherwise a_color is the
     * vertex colour. Fragment stage: a full 2-cycle N64 combiner evaluator driven by the 16
     * selectors in g_turok_cc_selectors, computing (a-b)*c+d with the RDP's wrap/clamp, then fog and
     * the alpha rules. */
    static const char *VS =
        "#version 130\n"
        /* a_pos is vec4: the static/dyn paths supply 3 components (w defaults to 1), while the
         * CPU near-clip path supplies the CLIP position with its real w and an identity u_mvp,
         * so the eye-plane cut survives (w is what perspective interpolation and the fog factor
         * both divide by - a pre-divided NDC vertex would break both). */
        "in vec4 a_pos;\n"
        "in vec2 a_uv;\n"
        "uniform vec4 u_clipp;\n"
        "in vec4 a_color;\n"
        "uniform mat4 u_mvp;\n"
        "uniform vec2 u_texScale;\n"
        /* Per-vertex UV quantisation: U = (tc*factor)>>16, then /32/width. u_texQ = factor/65536
         * (integer texel units per raw s,t), u_uvStep = 1/(32*width). With u_texQ == 0 the quantiser
         * is off and the plain float scale applies. */
        "uniform vec2 u_texQ;\n"
        "uniform vec2 u_uvStep;\n"
        /* Half-texel centre offset: the RDP adds 0.5 to u and v of every non-rect draw whose TEXTFILT
         * is not G_TF_POINT before dividing by the texture size, because a GL texel centre is at k+0.5
         * while an N64 fixed-point texcoord addresses the texel corner. Set per bind from the bound
         * texture's size: (0.5/w, 0.5/h).
         * (vault: turok/findings/half-texel-uv-centre-offset) */
        "uniform vec2 u_uvBias;\n"
        /* Texgen (reflection map): the look-at axes, already transformed by the live modelview and
         *   normalised. */
        "uniform int u_texgen;\n"
        "uniform vec3 u_lookat[2];\n"
        "uniform float u_fogMul, u_fogOff;\n"
        "uniform int u_useFog;\n"
        "uniform int u_lit;\n"
        "uniform int u_nlights;\n"
        "uniform vec3 u_ambient;\n"
        "uniform vec3 u_lcoeff[8];\n"
        "uniform vec3 u_lcol[8];\n"
        /* u_qlit / u_qfog select integer shade / fog truncation; both are always 0. The UV
         * quantiser (u_texQ) is always on: tex_scale carries the RDP tile shift. */
        "uniform int u_qlit;\n"
        "uniform float u_shadeGain;\n"
        "uniform int u_qfog;\n"
        "out vec2 v_uv;\n"
        "out vec4 v_color;\n"
        "out float v_fog;\n"
        /* Water reflection (turok_fx.h seam 2; u_fxw = 1 only on a TGFX_MF_WATER draw): the world point
         * from the clip position, the eye ray mirrored at the water and run to the sky plane, the sky
         * texcoord there and a Fresnel weight. Per vertex, as on the PICA. */
        "uniform int u_fxw;\n"
        "uniform mat4 u_fxpinv;\n"
        "uniform vec4 u_fxeye;\n"
        "uniform vec4 u_fxsky;\n"
        "uniform vec3 u_fxtint;\n"
        "out vec2 v_fxuv;\n"
        "out vec3 v_fxw;\n"
        /* The water's scene reflection (turok_fx.h seam 2b; u_fxw = 2 only on a TGFX_MF_WREFL draw): the mirror image at
         * the vertex's own screen point, or the baked map toward where its mirrored ray meets the walls round the water;
         * the sky plane for the rest. Per vertex, as on the PICA. */
        "uniform vec4 u_fxwp, u_fxsun, u_fxwf;\n"
        "uniform vec3 u_fxpl;\n"
        /* the baked map (fx_water 3): the walls, the capture point (w = 1: a map is bound), the fade at their height */
        "uniform vec4 u_fxbox, u_fxcap;\n"
        "uniform vec2 u_fxlid, u_fxclear;\n"
        "\n"
        "out vec4 v_fxr;\n"
        "out vec4 v_fxg;\n"
        "out float v_fxs;\n"
        "out vec4 v_fxa;\n"
        "out vec3 v_fxc;\n"
        "\n"
        "out vec2 v_fxk;\n"
        /* Heat warp (turok_fx.h seam 6; u_fxh = 1 only on a TGFX_MF_HEAT draw): the scene copy's texcoord
         * from the clip position (projective, so a world-space sheet samples the exact screen point per
         * fragment), displaced by two triangle waves of the object position, as on the PICA. a_color.r is the
         * displacement weight, a_color.a the alpha, a_uv the noise position. */
        "uniform int u_fxh;\n"
        "uniform vec4 u_fxhc[2];\n"
        "uniform vec4 u_fxhw[2];\n"
        "uniform vec4 u_fxhd, u_fxhr, u_fxhn;\n"
        "out vec4 v_fxhc;\n"
        "out vec2 v_fxhn;\n"
        "float fxh_tri(float x){ return 4.0 * abs(x - floor(x) - 0.5) - 1.0; }\n"
        /* Shell grass (turok_fx.h seam 7; u_fxg = 1 only on a TGFX_MF_GRASS draw): the floor copy lifted by the
         * shell's height plus the sway (a triangle wave along the noise s), the noise position from the object
         * position, and the ramp's (height above the water, distance) per pixel. Rows as on the PICA (fx[7]). */
        "uniform int u_fxg;\n"
        "uniform vec4 u_fxgv[8];\n"
        "out vec2 v_fxgr;\n"
        "out vec2 v_fxgm;\n"
        /* Skinned actors (turok_skin.h): a_pos.w is the vertex's bone code; as on the PICA. */
        "uniform int u_skin;\n"
        "uniform vec4 u_bones[57];\n"
        "void main(){\n"
        "  vec4 pos = a_pos;\n"
        "  mat3 nb = mat3(1.0);\n"
        "  if (u_skin == 1) {\n"
        "    int c = int(a_pos.w + 0.5), a = (c & 31) * 3, b = ((c >> 5) & 31) * 3;\n"
        "    float wb = float(c >> 10) / 62.0;\n"
        "    vec4 r0 = mix(u_bones[a], u_bones[b], wb), r1 = mix(u_bones[a + 1], u_bones[b + 1], wb), r2 = mix(u_bones[a + 2], u_bones[b + 2], wb);\n"
        "    pos = vec4(a_pos.xyz, 1.0);\n"
        "    pos = vec4(dot(r0, pos), dot(r1, pos), dot(r2, pos), 1.0);\n"
        "    nb = transpose(mat3(r0.xyz, r1.xyz, r2.xyz));\n"
        "  }\n"
        /* a_color is an UNSIGNED normalized byte, but a LIT vertex stores a SIGNED int8 normal in
         * cn; reinterpret each component as int8 (>=128 -> -256). A naive *255-128 would map byte
         * 0x7F (normal +127) to -1, i.e. every normal rotated 180 degrees.
         * Decoded unconditionally: texgen needs the normal even for a non-LIT material. */
        "  vec3 nrm = a_color.rgb * 255.0;\n"
        "  if (u_lit == 2) nrm = min(nrm, vec3(127.0)); else nrm -= 256.0 * step(128.0, nrm);\n"   /* 2: TGFX_MF_LITBAKED */
        "  if (u_skin == 1) nrm = nb * nrm;\n"
        "  if (u_lit >= 1) {\n"
        /* The RDP accumulates the shade in an int and truncates after every light: `int r = ambient;
         * r += intensity*col`, clamped. Reproduce it in 0..255 units, or the shade runs up to nl+1
         * levels brighter (float accumulation rounds to nearest). */
        "    vec3 s = (u_qlit == 1) ? floor(u_ambient * 255.0 + 0.5) : (u_ambient * 255.0);\n"
        "    for (int i = 0; i < 8; i++) {\n"
        "      if (i >= u_nlights) break;\n"
        "      float d = dot(nrm, u_lcoeff[i]) / 127.0;\n"
        "      if (d > 0.0) s = (u_qlit == 1) ? floor(s + d * (u_lcol[i] * 255.0))\n"
        "                                   : s + d * (u_lcol[i] * 255.0);\n"
        "    }\n"
        "    v_color = vec4(clamp(s * u_shadeGain, 0.0, 255.0) / 255.0, a_color.a);\n"
        "  } else {\n"
        "    v_color = a_color;\n"
        "  }\n"
        /* Texgen (MATERIAL_REFLECT_MAP): dot the raw int8 normal against the transformed look-at axis,
         * /127, clamp, then (d+1)/4 (G_TEXTURE_GEN; Turok never sets G_TEXTURE_GEN_LINEAR), and scale by
         * the material tex_scale, which carries the reflect-map `1<<(6+widthShift)` override.
         * The `* 65536` is required: tex_scale is `(multU/65536)/32/texW`, and the ordinary texcoord
         * path gets the /65536 back from the `(tc*sc)>>16` of the vertex load. The texgen path has no
         * >>16 (U = (int32)(dotx * multU)), so its uv is scaled by `tex_scale * 65536`. Without it the
         * reflect map samples texel (0,0).
         * (vault: turok/findings/p1-texgen-uv-floor-is-a-missing-65536-and-its-half-texel-bias) */
        "  if (u_texgen == 1) {\n"
        "    float dx = clamp(dot(nrm, u_lookat[0]) / 127.0, -1.0, 1.0);\n"
        "    float dy = clamp(dot(nrm, u_lookat[1]) / 127.0, -1.0, 1.0);\n"
        "    v_uv = vec2(dx + 1.0, dy + 1.0) * 0.25 * u_texScale * 65536.0 + u_uvBias;\n"
        "  } else if (u_texQ.x != 0.0 && u_texQ.y != 0.0) {\n"
        "    v_uv = floor(a_uv * u_texQ) * u_uvStep + u_uvBias;\n"
        "  } else {\n"
        "    v_uv = a_uv * u_texScale + u_uvBias;\n"
        "  }\n"
        "  vec4 p = u_mvp * pos;\n"
        "  v_fxgr = vec2(0.0); v_fxgm = vec2(0.0);\n"
        "  if (u_fxg >= 1) {\n"                     /* 2 = a flame's light on the world (seam 9), 3 4 = a shaped shadow (10): the same rows */
        "    vec4 o = vec4(a_pos.xyz, 1.0);\n"
        "    float gs = dot(u_fxgv[2], o), gt = dot(u_fxgv[3], o), gh = dot(u_fxgv[4], o);\n"
        "    vec3 d = u_fxgv[0].xyz * u_fxgv[6].x + u_fxgv[1].xyz * (fxh_tri(gs + u_fxgv[5].w) * u_fxgv[6].z);\n"
        "    if (u_fxg == 1) p = u_mvp * vec4(a_pos.xyz + d, 1.0);\n"      /* 2 keeps the world's own p: equal depths */
        "    v_uv = vec2(gs, gt);\n"
        /* the ramp: s = the height above the water (0.8 / 28, 0.8: FXG_RAMP_LAND / FXG_DEPTH), t = the vertex's
         * world distance from the eye / the range (the chunk LOD's radial metric, not the clip depth) */
        "    float gd = length(vec3((vec2(gs, gt) - u_fxgv[5].xy) * 20.0, gh - u_fxgv[5].z)) * u_fxgv[7].w;\n"
        "    v_fxgr = vec2(gh * 0.028571429 + 0.8, gd);\n"
        "    v_fxgm = vec2(gs, gt) * u_fxgv[7].x + u_fxgv[7].yz;\n"
        /* the colour fade (FXG_G_T0 0.29 .. FXG_G_T1 0.85): the shell's shade goes to 1 as the ramp's rgb does */
        "    float gg = clamp((0.85 - gd) * 1.7857143, 0.0, 1.0);\n"
        "    v_color = vec4((a_color.rgb * u_fxgv[0].w + u_fxgv[1].w) * (u_fxgv[6].y * gg + 1.0), a_color.a);\n"
        "  }\n"
        /* The fog factor is a uint8: (uint8)clamp(z*winv*mul+off, 0, 255), truncated to 1/255 before
         * interpolation. A negative w gives winv = INT16_MAX. */
        "  float fg = clamp(p.z / p.w * u_fogMul + u_fogOff, 0.0, 255.0);\n"
        "  if (u_qfog == 1) fg = floor(fg);\n"
        "  v_fog = fg / 255.0;\n"
        "  v_fxuv = vec2(0.0); v_fxw = vec3(0.0);\n"
        "  if (u_fxw == 1) {\n"
        "    vec4 wq = u_fxpinv * p; vec3 W = wq.xyz / wq.w;\n"
        "    vec3 D = W - u_fxeye.xyz;\n"
        "    float den = -D.y;\n"
        "    float t = min((u_fxeye.w - W.y) / max(den, 1.0), 12.0);\n"
        "    v_fxuv = (W.xz + D.xz * t) * u_fxsky.xy + u_fxsky.zw;\n"
        "    float cv = max(den, 0.0) * inversesqrt(max(dot(D, D), 1.0e-6));\n"
        "    float q = (1.0 - cv) * (1.0 - cv); q = q * q;\n"
        "    v_fxw = u_fxtint * ((0.12 + 0.88 * q) * step(0.0, den));\n"
        "  }\n"
        "  v_fxa = vec4(0.0); v_fxk = vec2(0.0); v_fxc = vec3(0.0);\n"
        "  if (u_fxw == 2) {\n"
        "    vec4 wq = u_fxpinv * p; vec3 W = wq.xyz / wq.w;\n"
        "    vec3 D = W - u_fxeye.xyz;\n"
        "    float den = -D.y;\n"
        "    vec3 R = vec3(D.x, den, D.z);\n"
        /* the reflection's ripple: long waves (~600-700 units) that the coarse 160-unit grid resolves as well as
         * the warp's fine one, so a cell switching grids at the warp's radius keeps its reflection (no pop) */
        "    float r0 = fxh_tri(dot(W.xz, vec2(0.00137, 0.00083)) + u_fxpl.z);\n"
        "    float r1 = fxh_tri(dot(W.xz, vec2(-0.00071, 0.00149)) - 1.37 * u_fxpl.z);\n"
        "    float tsk = min((u_fxeye.w - W.y) / max(den, 1.0), 12.0);\n"
        "    v_fxuv = (W.xz + D.xz * tsk) * u_fxsky.xy + u_fxsky.zw;\n"
        "    float cv = max(den, 0.0) * inversesqrt(max(dot(D, D), 1.0e-6));\n"
        "    float q = (1.0 - cv) * (1.0 - cv); q = q * q;\n"
        "    v_fxk.y = (0.12 + 0.88 * q) * 0.85 * step(0.0, den);\n"
        /* the mirror image at the vertex's own screen point, homogeneous, shifted by the ripple (world-scale: it does
         * not grow with w) */
        "    v_fxa = vec4(dot(u_fxhc[0], p) + u_fxpl.y * r0, dot(u_fxhc[1], p) + u_fxpl.y * r1, a_color.r, p.w);\n"
        /* the baked map: the ray tilted by the ripple, run to the nearer wall ahead of it (H), looked up from the capture
         * point (homogeneous, TurokFxWreflDraw.map); v_fxk.x = its share, gone before the ray clears the walls, and with the fog there (turok_fx.h seam 2b, "the fade") */
        "    if (u_fxcap.w > 0.5) {\n"
        "      R.xz += 2.0 * R.y * u_fxpl.y * vec2(r0, r1);\n"
        "      float tx = ((R.x > 0.0 ? u_fxbox.z : u_fxbox.x) - W.x) / (abs(R.x) > 1.0e-4 ? R.x : 1.0e-4);\n"
        "      float tz = ((R.z > 0.0 ? u_fxbox.w : u_fxbox.y) - W.z) / (abs(R.z) > 1.0e-4 ? R.z : 1.0e-4);\n"
        "      float th = min(abs(tx), abs(tz));\n"
        "      vec3 H = W + R * th;\n"
        "      vec3 d = H - u_fxcap.xyz; float q = length(d) + d.y;\n"
        "      v_fxc = vec3(d.xz * (0.5 / 1.5) + 0.5 * q, q);\n"
        "      v_fxk.x = clamp(u_fxlid.x - H.y * u_fxlid.y, 0.0, 1.0)"
        " * clamp(dot(R, d) * inversesqrt(max(dot(R, R) * dot(d, d), 1.0e-6)) * 2.25 - 0.585, 0.0, 1.0)"
        " * clamp(u_fxclear.x + u_fxclear.y / max(p.w * (1.0 + th), 1.0e-4), 0.0, 1.0);\n"
        "    }\n"
        /* the surface (fx_water_warp): the copy at the pixel's own place, shifted by two faster waves (a
         * world-scale shift: the homogeneous offset does not grow with w, so far water wobbles less on screen);
         * the glints' two scrolling noise positions and the sun's specular term along the mirrored ray */
        "    float q0 = fxh_tri(dot(W.xz, vec2(0.0071, 0.0043)) + u_fxwp.w);\n"
        "    float q1 = fxh_tri(dot(W.xz, vec2(-0.0049, 0.0062)) - 1.7 * u_fxwp.w);\n"
        /* the near field: the amplitude fades to zero by the radius (eye distance), so far water is not shifted */
        "    float kw = u_fxwp.x * clamp(u_fxwf.x - length(D) * u_fxwf.y, 0.0, 1.0);\n"
        "    v_fxr = vec4(dot(u_fxhc[0], p) + kw * q0, dot(u_fxhc[1], p) + kw * q1, a_color.g, p.w);\n"
        "    float gp = 0.35 * u_fxwp.w;\n"
        "    v_fxg = vec4(W.xz * 0.0041 + vec2(gp, 0.31 * gp), vec2(W.x * 0.0049 - W.z * 0.0029, W.x * 0.0029 + W.z * 0.0049) - vec2(0.47 * gp, gp));\n"
        "    float sd = max(dot(normalize(R), u_fxsun.xyz), 0.0); sd = sd * sd; sd = sd * sd;\n"
        "    v_fxs = sd * sd * u_fxsun.w;\n"
        "  }\n"
        "  v_fxhc = vec4(0.0); v_fxhn = vec2(0.0);\n"
        "  if (u_fxh == 1) {\n"
        "    float w0 = fxh_tri(dot(u_fxhw[0].xyz, a_pos.xyz) + u_fxhw[0].w);\n"
        "    float w1 = fxh_tri(dot(u_fxhw[1].xyz, a_pos.xyz) + u_fxhw[1].w);\n"
        "    float k = clamp(p.w * u_fxhr.x + u_fxhr.y, 0.0, 1.0) * clamp(p.w * u_fxhr.z + u_fxhr.w, 0.0, 1.0)\n"
        "            * a_color.r * p.w;\n"
        "    vec2 st = vec2(dot(u_fxhc[0], p), dot(u_fxhc[1], p)) + (u_fxhd.xy * w0 + u_fxhd.zw * w1) * k;\n"
        "    v_fxhc = vec4(st, 0.0, p.w);\n"
        "    v_fxhn = a_uv * u_fxhn.xy + u_fxhn.zw;\n"
        "  }\n"
        "  gl_Position = p;\n"
        "  gl_ClipDistance[0] = dot(u_clipp, p);\n"
        "}\n";
    static const char *FS =
        "#version 130\n"
        "in vec2 v_uv;\n"
        "in vec4 v_color;\n"
        "in float v_fog;\n"
        "uniform sampler2D u_tex;\n"
        /* Second texture unit (TGFX_MF_TEX1): the RDP's TILE1. Only the two-tile combiners
         * (G_CC_MULTIBIT_ALPHA and friends) read it, and they read it at the SAME uv as TILE0, so
         * one uv attribute serves both tiles exactly as the RDP texrect does. */
        "uniform sampler2D u_tex1;\n"
        "uniform int u_useTex1;\n"
        "uniform int u_useTex;\n"
        "uniform int u_useFog;\n"
        "uniform vec4 u_prim;\n"
        "uniform vec4 u_env;\n"
        "uniform vec4 u_fogColor;\n"
        "uniform float u_alphaRef;\n"
        "uniform int u_opaque;\n"
        "uniform int u_edge;\n"
        /* TEX_EDGE discard threshold (TGFX_GL_EDGE_REF). */
        "uniform float u_edgeref;\n"
        "uniform int u_amask;\n"
        "uniform float u_lod;\n"
        "uniform float u_primlod;\n"
        "uniform int u_cc[16];\n"
        /* Cycle: Turok's world is G_CYC_1CYCLE, and the cycle-2 combiner runs only when the draw is
         * 2-cycle. Running it unconditionally would multiply the cycle-1 result by a second cycle for
         * every mode whose cycle 2 is not PASS2 (e.g. mode 12 TRILERP__MODULATERGB2 = TEXEL0*SHADE).
         * Published per draw. */
        "uniform int u_2cyc;\n"
        /* Draw-ID attribution (TUROK_NATIVE_IDBUF): when .a > 0.5 every fragment of the draw is painted
         * with its mesh-id colour instead of shading, so a captured frame shows which draw owns each
         * pixel. A diagnostic mode, never the default. */
        "uniform vec4 u_idc;\n"
        /* u_fogvis: nonzero paints the fog factor as greyscale; the host always uploads 0. */
        "uniform int u_fogvis;\n"
        "uniform int u_fxw;\n"
        "uniform sampler2D u_fxtex;\n"
        "in vec2 v_fxuv;\n"
        "in vec3 v_fxw;\n"
        "uniform int u_fxh;\n"
        "uniform sampler2D u_fxhcopy;\n"
        "uniform sampler2D u_fxhnoise;\n"
        "in vec4 v_fxhc;\n"
        "in vec2 v_fxhn;\n"
        "uniform int u_fxg;\n"
        "uniform sampler2D u_fxgramp;\n"
        "uniform float u_fxgref;\n"
        "uniform int u_fxgm;\n"
        "uniform sampler2D u_fxgmask;\n"
        "in vec2 v_fxgr;\n"
        "in vec2 v_fxgm;\n"
        "uniform sampler2D u_fxmir;\n"
        "uniform int u_fxmiron;\n"
        "uniform sampler2D u_fxmap;\n"
        "uniform vec4 u_fxcap;\n"
        "uniform float u_fxskon;\n"
        "uniform vec3 u_fxtint;\n"
        "uniform vec4 u_fxwp;\n"
        "in vec4 v_fxr;\n"
        "in vec4 v_fxg;\n"
        "in float v_fxs;\n"
        "in vec4 v_fxa;\n"
        "in vec3 v_fxc;\n"
        "\n"
        "in vec2 v_fxk;\n"
        "out vec4 fragColor;\n"
        "#define WRAP(x, low, high) mod((x)-(low), (high)-(low)) + (low)\n"
        /* rgb selector -> vec3 (G_CCMUX_*: 0 COMBINED,1 TEXEL0,2 TEXEL1,3 PRIM,4 SHADE,5 ENV,
         * 6 one, 7 COMBINED_ALPHA, 8/9 TEXEL0/1_ALPHA, 10 PRIM_A, 11 SHADE_A, 12 ENV_A,
         * 13 LOD, 14 PRIM_LOD, 31 zero) */
        "vec3 cc_rgb(int m, vec4 t0, vec4 t1, vec4 pr, vec4 en, vec4 sh, vec4 cb) {\n"
        "  if (m == 0) return cb.rgb;\n"
        "  if (m == 1) return t0.rgb;\n"
        "  if (m == 2) return t1.rgb;\n"
        "  if (m == 3) return pr.rgb;\n"
        "  if (m == 4) return sh.rgb;\n"
        "  if (m == 5) return en.rgb;\n"
        "  if (m == 6) return vec3(1.0);\n"
        "  if (m == 7) return vec3(cb.a);\n"
        "  if (m == 8) return vec3(t0.a);\n"
        "  if (m == 9) return vec3(t1.a);\n"
        "  if (m == 10) return vec3(pr.a);\n"
        "  if (m == 11) return vec3(sh.a);\n"
        "  if (m == 12) return vec3(en.a);\n"
        "  if (m == 13) return vec3(u_lod);\n"
        "  if (m == 14) return vec3(u_primlod);\n"
        "  return vec3(0.0);\n"
        "}\n"
        /* alpha selector -> float (G_ACMUX_*: 0 COMBINED,1 TEXEL0,2 TEXEL1,3 PRIM,4 SHADE,5 ENV,
         * 6 one, 7 zero; note LOD_FRACTION aliases 0 and PRIM_LOD_FRAC aliases 6) */
        "float cc_a(int m, vec4 t0, vec4 t1, vec4 pr, vec4 en, vec4 sh, vec4 cb) {\n"
        "  if (m == 0) return cb.a;\n"
        "  if (m == 1) return t0.a;\n"
        "  if (m == 2) return t1.a;\n"
        "  if (m == 3) return pr.a;\n"
        "  if (m == 4) return sh.a;\n"
        "  if (m == 5) return en.a;\n"
        "  if (m == 6) return 1.0;\n"
        "  return 0.0;\n"
        "}\n"
        "vec4 cc_cycle(ivec4 rgb, ivec4 al, vec4 t0, vec4 t1, vec4 pr, vec4 en, vec4 sh, vec4 cb) {\n"
        "  vec3 r = (cc_rgb(rgb.r,t0,t1,pr,en,sh,cb) - cc_rgb(rgb.g,t0,t1,pr,en,sh,cb))"
        " * cc_rgb(rgb.b,t0,t1,pr,en,sh,cb) + cc_rgb(rgb.a,t0,t1,pr,en,sh,cb);\n"
        "  float a = (cc_a(al.r,t0,t1,pr,en,sh,cb) - cc_a(al.g,t0,t1,pr,en,sh,cb))"
        " * cc_a(al.b,t0,t1,pr,en,sh,cb) + cc_a(al.a,t0,t1,pr,en,sh,cb);\n"
        "  return vec4(r, a);\n"
        "}\n"
        "void main(){\n"
        "  if (u_idc.a > 0.5) { fragColor = vec4(u_idc.rgb, 1.0); return; }\n"
        "  if (u_fogvis == 1) { fragColor = vec4(vec3(v_fog), 1.0); return; }\n"
        /* the heat warp: the displaced copy x the material's tint, alpha = noise gate x vertex alpha (one
         * TEV stage on the PICA: MODULATE(TEXTURE0, CONSTANT), MODULATE(TEXTURE1.a, PRIMARY.a)) */
        "  if (u_fxh == 1) {\n"
        "    fragColor = vec4(texture(u_fxhcopy, v_fxhc.xy / v_fxhc.w).rgb * u_prim.rgb,\n"
        "                     texture(u_fxhnoise, v_fxhn).a * v_color.a);\n"
        "    return;\n"
        "  }\n"
        "  if (u_fxg == 4) { fragColor = vec4(0.0, 0.0, 0.0, texture(u_tex1, vec2(v_fxgr.x, 0.5)).a); return; }\n"
        "  if (u_fxg == 3) {\n"                      /* a shaped shadow (seam 10): the PICA's c3d_fx_plan_shade */
        "    vec4 o = texture(u_tex, v_uv), w = texture(u_tex1, vec2(v_fxgr.x, 0.5));\n"
        "    float past = clamp((w.a - o.a) * 16.0 - 6.0 * 16.0 / 255.0, 0.0, 1.0);\n"      /* TURFX_SHADE_GAIN, _BIAS */
        "    vec3 l = o.rgb * w.rgb * (1.0 - past);\n"
        "    if (l.r <= 2.0 / 255.0) discard;\n"
        "    fragColor = vec4(l * u_prim.rgb, 1.0); return; }\n"
        "  if (u_fxg == 2) {\n"
        "    vec3 l = texture(u_tex, v_uv).rgb * texture(u_tex1, vec2(v_fxgr.x, 0.5)).rgb;\n"
        "    if (l.r <= 2.0 / 255.0) discard;\n"                /* empty: the pixel stays free for the next one (stencil) */
        "    fragColor = vec4(l * u_prim.rgb, 1.0); return; }\n"
        "  if (u_fxg == 1) {\n"
        /* shell grass: alpha = noise rank - (1 - ramp), kept above the shell's reference (the PICA's SUBTRACT
         * stage and alpha test); rgb = the noise variation faded to 0.5 (ENV) by the ramp's rgb, x shade x the
         * identity's tint (PRIM = 2 x the ground's colour), then the fog: the PICA's stages 0-2 */
        "    vec4 n = texture(u_tex, v_uv);\n"
        "    vec4 gr = texture(u_fxgramp, v_fxgr);\n"
        "    float ga = n.a - (1.0 - gr.a);\n"
        "    if (u_fxgm == 1) ga -= 1.0 - texture(u_fxgmask, v_fxgm).a;\n"   /* the baked mask (PICA: stage 1's SUBTRACT) */
        "    if (ga <= u_fxgref) discard;\n"
        "    vec3 g = mix(u_env.rgb, n.rgb, gr.rgb) * v_color.rgb * u_prim.rgb;\n"
        "    if (u_useFog == 1) g = mix(g, u_fogColor.rgb, v_fog);\n"
        "    fragColor = vec4(g, 1.0);\n"
        "    return;\n"
        "  }\n"
        /* the water's scene reflection over the water (seam 2b), blended by the Fresnel weight (the framebuffer alpha is
         * kept by the blend): the mirror image where it has one, the sky plane elsewhere; or the baked map, over the sky
         * the water draw already added. v_fxa.z, v_fxr.z: the cell's weight and that of the cells drawn after it */
        "  if (u_fxw == 2) {\n"
        "    vec3 sky = texture(u_fxtex, v_fxuv).rgb * u_fxtint;\n"
        "    vec4 mr = (u_fxmiron == 1) ? textureProj(u_fxmir, v_fxa.xyw) : vec4(0.0);\n"
        "    vec3 r = sky * (1.0 - mr.a) + mr.rgb;\n"           /* the image is empty where nothing was drawn (alpha 0, colour 0) */
        "    float a = v_fxk.y * mix(u_fxskon, 1.0, mr.a);\n"
        "    if (u_fxcap.w > 0.5) { vec4 cb = textureProj(u_fxmap, v_fxc);\n"
        "      r = max(cb.rgb - sky * (1.0 - v_fxk.y), 0.0); a = v_fxk.y * v_fxk.x * cb.a; }\n"
        "    else if (u_fxwp.y < 0.5) a = 0.0;\n"
        "    if (u_useFog == 1) r = mix(r, u_fogColor.rgb, v_fog);\n"
        "    float gl = 0.0;\n"
        "    if (u_fxwp.z > 0.0) { float n = texture(u_fxhnoise, v_fxg.xy).a * texture(u_fxhnoise, v_fxg.zw).a;\n"
        "      gl = u_fxwp.z * v_fxs * n * n * (u_useFog == 1 ? 1.0 - v_fog : 1.0); }\n"
        "    if (u_fxwp.x > 0.0) {\n"
        "      vec3 base = textureProj(u_fxhcopy, v_fxr.xyw).rgb;\n"
        "      fragColor = vec4(mix(base, r, a) + gl * vec3(1.0, 0.95, 0.8), v_fxa.z / max(1.0 - v_fxr.z, 1.0e-4));\n"
        "    } else {\n"
        "      a = max(a, min(gl, 1.0));\n"
        "      fragColor = vec4(r + gl * vec3(1.0, 0.95, 0.8) / max(a, 0.05), a * v_fxa.z / max(1.0 - a * v_fxr.z, 1.0e-4));\n"
        "    }\n"
        "    return;\n"
        "  }\n"
        "  vec4 t0 = (u_useTex == 1) ? texture(u_tex, v_uv) : vec4(1.0);\n"
        "  vec4 t1 = (u_useTex1 == 1) ? texture(u_tex1, v_uv) : t0;\n"   /* TEXEL1: a real second tile when bound, else TEXEL0 (TRILERP collapses) */
        "  vec4 c0 = cc_cycle(ivec4(u_cc[0],u_cc[1],u_cc[2],u_cc[3]), ivec4(u_cc[4],u_cc[5],u_cc[6],u_cc[7]), t0,t1,u_prim,u_env,v_color,vec4(0.0));\n"
        /* The RDP wraps between cycles only and skips cycle 2 for G_CYC_1CYCLE. */
        "  vec4 c;\n"
        "  if (u_2cyc == 1) {\n"
        "    c0 = WRAP(c0, -1.01, 1.01);\n"
        "    c = cc_cycle(ivec4(u_cc[8],u_cc[9],u_cc[10],u_cc[11]), ivec4(u_cc[12],u_cc[13],u_cc[14],u_cc[15]), t0,t1,u_prim,u_env,v_color,c0);\n"
        "  } else {\n"
        "    c = c0;\n"
        "  }\n"
        "  c = WRAP(c, -0.51, 1.51);\n"
        "  c = clamp(c, 0.0, 1.0);\n"
        "  if (u_opaque == 1) c.a = 1.0;\n"   /* opaque world: full framebuffer alpha */
        /* TEX_EDGE (CVG_X_ALPHA) tests the combiner output alpha (not the raw texel): `if (a > 0.19)
         * a = 1.0; else discard;`. The alpha threshold (G_AC_THRESHOLD, the MATERIAL_MASK path) then
         * discards on < 8/256 of the same value. Order: edge, threshold, output.
         * (vault: turok/findings/tex-edge-rule-corrected) */
        "  if (u_edge == 1) { if (c.a > u_edgeref) c.a = 1.0; else discard; }\n"
        "  if (u_amask == 1 && c.a < 8.0 / 256.0) discard;\n"
        "  if (u_alphaRef > 0.0 && c.a < u_alphaRef) discard;\n"
        "  if (u_fxw == 1) c.rgb = min(c.rgb + texture(u_fxtex, v_fxuv).rgb * v_fxw, vec3(1.0));\n"
        "  if (u_useFog == 1) c.rgb = mix(c.rgb, u_fogColor.rgb, v_fog);\n"
        "  fragColor = c;\n"
        "}\n";
    GLuint vs = compile(GL_VERTEX_SHADER, VS);
    GLuint fs = compile(GL_FRAGMENT_SHADER, FS);
    if (!vs || !fs) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glBindAttribLocation(p, 0, "a_pos");
    glBindAttribLocation(p, 1, "a_uv");
    glBindAttribLocation(p, 2, "a_color");
    glLinkProgram(p);
    GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024]; glGetProgramInfoLog(p, sizeof log, NULL, log);
        fprintf(stderr, "[tgfx_gl] program link failed: %s\n", log);
        glDeleteProgram(p); return 0;
    }
    glDeleteShader(vs); glDeleteShader(fs);
    return p;
}

/* ============================ lifecycle ============================ */
void tgfx_init(void) {
    if (s_inited) return;
    s_inited = 1;
    s_prog = build_program();
    if (s_prog) {
        s_u_mvp      = glGetUniformLocation(s_prog, "u_mvp");
        s_u_skin     = glGetUniformLocation(s_prog, "u_skin");
        s_u_bones    = glGetUniformLocation(s_prog, "u_bones[0]");
        s_u_texScale = glGetUniformLocation(s_prog, "u_texScale");
        s_u_fogMul   = glGetUniformLocation(s_prog, "u_fogMul");
        s_u_fogOff   = glGetUniformLocation(s_prog, "u_fogOff");
        s_u_useFog   = glGetUniformLocation(s_prog, "u_useFog");
        s_u_useTex   = glGetUniformLocation(s_prog, "u_useTex");
        s_u_prim     = glGetUniformLocation(s_prog, "u_prim");
        s_u_env      = glGetUniformLocation(s_prog, "u_env");
        s_u_fogColor = glGetUniformLocation(s_prog, "u_fogColor");
        s_u_tex      = glGetUniformLocation(s_prog, "u_tex");
        s_u_tex1     = glGetUniformLocation(s_prog, "u_tex1");
        s_u_useTex1  = glGetUniformLocation(s_prog, "u_useTex1");
        s_u_alphaRef = glGetUniformLocation(s_prog, "u_alphaRef");
        s_u_opaque   = glGetUniformLocation(s_prog, "u_opaque");
        s_u_lit      = glGetUniformLocation(s_prog, "u_lit");
        s_u_nlights  = glGetUniformLocation(s_prog, "u_nlights");
        s_u_ambient  = glGetUniformLocation(s_prog, "u_ambient");
        s_u_lcoeff   = glGetUniformLocation(s_prog, "u_lcoeff[0]");
        s_u_lcol     = glGetUniformLocation(s_prog, "u_lcol[0]");
        s_u_cc       = glGetUniformLocation(s_prog, "u_cc[0]");
        s_u_edge     = glGetUniformLocation(s_prog, "u_edge");
        s_u_edgeref  = glGetUniformLocation(s_prog, "u_edgeref");
        s_u_amask    = glGetUniformLocation(s_prog, "u_amask");
        s_u_2cyc     = glGetUniformLocation(s_prog, "u_2cyc");
        s_u_lod      = glGetUniformLocation(s_prog, "u_lod");
        s_u_primlod  = glGetUniformLocation(s_prog, "u_primlod");
        s_u_shadeGain = glGetUniformLocation(s_prog, "u_shadeGain");
        s_u_texgen   = glGetUniformLocation(s_prog, "u_texgen");
        s_u_lookat   = glGetUniformLocation(s_prog, "u_lookat[0]");
        s_u_texQ     = glGetUniformLocation(s_prog, "u_texQ");
        s_u_uvStep   = glGetUniformLocation(s_prog, "u_uvStep");
        s_u_uvBias   = glGetUniformLocation(s_prog, "u_uvBias");
        s_u_qlit     = glGetUniformLocation(s_prog, "u_qlit");
        s_u_qfog     = glGetUniformLocation(s_prog, "u_qfog");
        s_u_idc      = glGetUniformLocation(s_prog, "u_idc");
        s_u_fogvis   = glGetUniformLocation(s_prog, "u_fogvis");
        fx_gl_init(s_prog);
    }
    s_lit_n = 0;
    s_lit_amb[0] = s_lit_amb[1] = s_lit_amb[2] = 0.0f;
    /* One VAO owns the stream/attribute layout, re-specified per draw from the bound VBO
     * (a VAO captures the buffer binding at glVertexAttribPointer time, so re-issuing the
     * pointers after binding the right VBO is what actually wires the stream). */
    glGenVertexArrays(1, &s_vao);
    glGenBuffers(1, &s_dyn_vbo);

    mat_identity(s_proj);
    s_mvdepth = 0;
    mat_identity(s_mvstack[0]);
    s_bound_valid = 0;
    s_native_prog_bound = 0;
    for (int i = 0; i < 4; i++) s_fog_rgba[i] = 0;
    fprintf(stderr, "[tgfx] OpenGL backend ready (prog=%u)\n", (unsigned)s_prog);
}
