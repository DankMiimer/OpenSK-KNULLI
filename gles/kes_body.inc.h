/* Part of the engine's game/player_body.c (screen.py puts it there): a blow struck while walking. The legs walk on and the
 * upper body strikes; the engine leaves the hips with the legs, so that all of the turn, up to 100 degrees, is in the lowest
 * joint of the back, and the belly is wrung thin. Skyrim's own clips for it (1hm_walkfwdattackright.hkx) turn the hips half
 * the way and the back a little more in each of its bones. So does this; the chest points where the blow has it. */
static void kes_q_mul(const f32 a[4], const f32 b[4], f32 q[4]) {
    const f32 x = b[0], y = b[1], z = b[2], w = b[3];
    q[0] = a[3] * x + a[0] * w + a[1] * z - a[2] * y;
    q[1] = a[3] * y - a[0] * z + a[1] * w + a[2] * x;
    q[2] = a[3] * z + a[0] * y - a[1] * x + a[2] * w;
    q[3] = a[3] * w - a[0] * x - a[1] * y - a[2] * z;
}
/* The bone points `want` in the model, turned by `angle` about the upright; its parent points `par`. */
static void kes_q_set(OskAnimPose *p, int bone, const f32 par[4], f32 want[4], f32 angle) {
    const f32 up[4] = {0.f, 0.f, sinf(0.5f * angle), cosf(0.5f * angle)}, back[4] = {-par[0], -par[1], -par[2], par[3]};
    f32 q[4];
    kes_q_mul(up, want, q);
    memcpy(want, q, sizeof q);
    kes_q_mul(back, want, q);
    p->qx[bone] = q[0], p->qy[bone] = q[1], p->qz[bone] = q[2], p->qw[bone] = q[3];
}
static void kes_strike(const BRig *r, OskAnimPose *legs, OskAnimPose *act, f32 w) {
    const int com = r->spine >= 0 ? r->skel.parent[r->spine] : -1;
    if (com < 0 || r->hips < 0 || r->skel.parent[r->hips] != com || r->spines[1] < 0 || r->spines[2] < 0 ||
        r->skel.parent[r->spines[1]] != r->spine || r->skel.parent[r->spines[2]] != r->spines[1]) {
        spine_keep(r, legs, act);
        return;
    }
    static const f32 share[3] = {0.6f, 0.8f, 1.f};
    f32 par[4], hips[4], blow[4], back[3][4], thigh[2][4];
    bone_turn(r, legs, com, par);
    bone_turn(r, legs, r->hips, hips);
    bone_turn(r, act, r->hips, blow);
    for (int i = 0; i < 3; i++) bone_turn(r, act, r->spines[i], back[i]);
    for (int i = 0; i < 2; i++) if (r->thigh[i] >= 0) bone_turn(r, legs, r->thigh[i], thigh[i]);
    /* how far the blow turns the hips from where the legs have them */
    const f32 inv[4] = {-hips[0], -hips[1], -hips[2], hips[3]};
    f32 d[4];
    kes_q_mul(blow, inv, d);
    f32 turn = 2.f * atan2f(d[2], d[3]);
    if (turn > 3.14159265f) turn -= 6.2831853f;
    if (turn < -3.14159265f) turn += 6.2831853f;
    kes_q_set(legs, r->hips, par, hips, 0.5f * w * turn);
    for (int i = 0; i < 2; i++) /* the legs stay on their way */
        if (r->thigh[i] >= 0 && r->skel.parent[r->thigh[i]] == r->hips) kes_q_set(legs, r->thigh[i], hips, thigh[i], 0.f);
    for (int i = 0; i < 3; i++) kes_q_set(act, r->spines[i], i ? back[i - 1] : par, back[i], (share[i] - 1.f) * turn);
}