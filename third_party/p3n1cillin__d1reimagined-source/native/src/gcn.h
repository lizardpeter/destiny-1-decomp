// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: GCN (Sea Islands / GFX7, the PS4 GPU) instruction decoder and disassembler.
// The shader translator builds on the decoder; the disassembler is for reading shaders.
#pragma once
#include <stddef.h>
#include <stdint.h>

enum GcnEnc {
    GCN_SOP2, GCN_SOPK, GCN_SOP1, GCN_SOPC, GCN_SOPP, GCN_SMRD,
    GCN_VOP2, GCN_VOP1, GCN_VOPC, GCN_VOP3, GCN_VINTRP,
    GCN_DS, GCN_MUBUF, GCN_MTBUF, GCN_MIMG, GCN_EXP, GCN_UNKNOWN,
};

typedef struct {
    int enc;           // GcnEnc
    unsigned op;       // opcode within the encoding (VOP3: 0..511, VOPC/VOP2/VOP1 forms included)
    unsigned dwords;   // instruction length including any literal
    uint32_t w0, w1;   // first and second dword (w1 for 64-bit encodings)
    uint32_t literal;  // the 32-bit literal, if has_literal
    int has_literal;
} GcnInst;

// Decode one instruction from code[0..n_dwords). Returns 0 on success.
int gcn_decode(const uint32_t* code, size_t n_dwords, GcnInst* out);

// Opcode name, or NULL if unknown. For VOP3, op is the 9-bit VOP3 opcode.
const char* gcn_op_name(int enc, unsigned op);
const char* gcn_enc_name(int enc);

// Disassemble one instruction at byte offset pc into buf. Returns buf.
char* gcn_disasm(const GcnInst* in, uint32_t pc, char* buf, size_t len);

// s_endpgm or s_setpc_b64 (the end of a fetch shader)
int gcn_is_end(const GcnInst* in);
