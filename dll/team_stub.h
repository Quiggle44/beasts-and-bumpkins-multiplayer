/* Génère la routine qui remplace une comparaison de propriétaires par une comparaison d'équipes.
 * site : mov r1,[a+0xf7] ; mov r2,[b+0xf7] ; cmp r8,r8 (14 octets). La routine refait les deux lectures
 * (r1, r2 = vrais propriétaires), puis positionne ZF selon team[r1] == team[r2], sans toucher aux registres. */
static int put32(u8 *b, int k, u32 v) { bb_memcpy(b + k, &v, 4); return k + 4; }
static int team_stub(u8 *b, const u8 *site, u8 *slot, const u8 *team) {
    int k = 0;
        u8 ra = (u8)((site[13] >> 3) & 7), rb = (u8)(site[13] & 7);     /* les deux registres comparés (al..bl) */
        for (int j = 0; j < 12; j++) b[k++] = site[j];                 /* les deux lectures d'origine */
        b[k++] = 0x88; b[k++] = (u8)(0x05 | ra << 3); k = put32(b, k, (u32)&slot[0]);   /* mov [slot0], ra */
        b[k++] = 0x88; b[k++] = (u8)(0x05 | rb << 3); k = put32(b, k, (u32)&slot[1]);   /* mov [slot1], rb */
        b[k++] = 0x50; b[k++] = 0x51;                                    /* push eax ; push ecx */
        b[k++] = 0x0f; b[k++] = 0xb6; b[k++] = 0x05; k = put32(b, k, (u32)&slot[0]); /* movzx eax,[slot0] */
        b[k++] = 0x0f; b[k++] = 0xb6; b[k++] = 0x80; k = put32(b, k, (u32)team);         /* movzx eax,[eax+TEAM] */
        b[k++] = 0x0f; b[k++] = 0xb6; b[k++] = 0x0d; k = put32(b, k, (u32)&slot[1]); /* movzx ecx,[slot1] */
        b[k++] = 0x0f; b[k++] = 0xb6; b[k++] = 0x89; k = put32(b, k, (u32)team);         /* movzx ecx,[ecx+TEAM] */
        b[k++] = 0x38; b[k++] = 0xc8;                                    /* cmp al, cl */
        b[k++] = 0x59; b[k++] = 0x58; b[k++] = 0xc3;                     /* pop ecx ; pop eax ; ret (drapeaux gardés) */
    return k;
}
