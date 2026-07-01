// ================= FUN_8004afc4 @ 8004afc4 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_8004afc4(void)

{
  int *piVar1;
  code *pcVar2;
  int iVar3;
  int unaff_s0;
  int unaff_s1;
  short sVar4;
  
  if (*(short *)(unaff_s1 + 0x1dc) < 1) {
    iVar3 = *(int *)(unaff_s1 + 0x130);
  }
  else {
    FUN_8004c51c(unaff_s1,unaff_s0);
    iVar3 = *(int *)(unaff_s1 + 0x130);
  }
  if (iVar3 << 0xe < 0) {
    return;
  }
  *(float *)(unaff_s0 + 0x194) = *(float *)(unaff_s0 + 0x194) - DAT_800b6ba0;
  if (*(float *)(unaff_s0 + 0x194) < 0.0) {
    *(undefined4 *)(unaff_s0 + 0x194) = 0;
    sVar4 = *(short *)(unaff_s1 + 0x1dc);
  }
  else {
    sVar4 = *(short *)(unaff_s1 + 0x1dc);
  }
  if (sVar4 < 1) {
    if (*(int *)(unaff_s0 + 0x20) == 10) {
      iVar3 = *(int *)(unaff_s0 + 0x188);
    }
    else {
      *(undefined4 *)(unaff_s0 + 300) = 0;
      *(undefined4 *)(unaff_s0 + 0x198) = DAT_800f2d5c;
      FUN_8004c080(unaff_s1,10);
      if (*(short *)(*(int *)(unaff_s1 + 0x18) + 0x44) == 0) {
        _DAT_80112c74 = _DAT_80112c74 | 0x104;
      }
      else {
        _DAT_80112c74 = _DAT_80112c74 | 0x208;
      }
      _DAT_80112c98 = 0;
      iVar3 = *(int *)(unaff_s0 + 0x188);
    }
  }
  else {
    iVar3 = *(int *)(unaff_s0 + 0x188);
  }
  FUN_8004c670(unaff_s0 + 0x1ac,iVar3 + 0x18);
  FUN_8004c670(unaff_s0 + 0x1c4,*(int *)(unaff_s0 + 0x188) + 0xc);
  FUN_8004c1d8(unaff_s1,unaff_s0);
  if (-1 < *(int *)(unaff_s0 + 0x20)) {
    pcVar2 = *(code **)(*(int *)(unaff_s0 + 0x170) + *(int *)(unaff_s0 + 0x20) * 0x14 + 4);
    if (pcVar2 == (code *)0x0) {
      piVar1 = *(int **)(unaff_s0 + 0x188);
      goto LAB_8004b120;
    }
    (*pcVar2)(unaff_s1,unaff_s0);
  }
  piVar1 = *(int **)(unaff_s0 + 0x188);
LAB_8004b120:
  if (*(int *)(unaff_s0 + 0x18) < *piVar1) {
    *(int **)(unaff_s0 + 0x188) = piVar1 + 9;
    FUN_8004bae8(unaff_s1,unaff_s0);
    iVar3 = *(int *)(unaff_s0 + 0x20);
  }
  else {
    iVar3 = *(int *)(unaff_s0 + 0x20);
  }
  if ((iVar3 != 0) && (iVar3 != 1)) {
    *(undefined4 *)(unaff_s0 + 0xcc) = *(undefined4 *)(*(int *)(unaff_s0 + 0x188) + 4);
  }
  return;
}



// ================= FUN_8004b0a4 @ 8004b0a4 =================

void FUN_8004b0a4(void)

{
  int in_v0;
  int *piVar1;
  int iVar2;
  code *pcVar3;
  uint in_t5;
  int unaff_s0;
  undefined4 unaff_s1;
  undefined4 in_f0;
  
  *(uint *)(in_v0 + 0x8cc4) = in_t5 | 0x208;
  *(undefined4 *)(in_v0 + 0x8ce8) = in_f0;
  FUN_8004c670(unaff_s0 + 0x1ac,*(int *)(unaff_s0 + 0x188) + 0x18);
  FUN_8004c670(unaff_s0 + 0x1c4,*(int *)(unaff_s0 + 0x188) + 0xc);
  FUN_8004c1d8(unaff_s1,unaff_s0);
  if (-1 < *(int *)(unaff_s0 + 0x20)) {
    pcVar3 = *(code **)(*(int *)(unaff_s0 + 0x170) + *(int *)(unaff_s0 + 0x20) * 0x14 + 4);
    if (pcVar3 == (code *)0x0) {
      piVar1 = *(int **)(unaff_s0 + 0x188);
      goto LAB_8004b120;
    }
    (*pcVar3)(unaff_s1,unaff_s0);
  }
  piVar1 = *(int **)(unaff_s0 + 0x188);
LAB_8004b120:
  if (*(int *)(unaff_s0 + 0x18) < *piVar1) {
    *(int **)(unaff_s0 + 0x188) = piVar1 + 9;
    FUN_8004bae8(unaff_s1,unaff_s0);
    iVar2 = *(int *)(unaff_s0 + 0x20);
  }
  else {
    iVar2 = *(int *)(unaff_s0 + 0x20);
  }
  if ((iVar2 != 0) && (iVar2 != 1)) {
    *(undefined4 *)(unaff_s0 + 0xcc) = *(undefined4 *)(*(int *)(unaff_s0 + 0x188) + 4);
  }
  return;
}



// ================= FUN_80048f84 @ 80048f84 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_80048f84(int param_1,int param_2)

{
  if (((_DAT_80112c74 & 0xc) == 0xc) && (*(int *)(param_2 + 0x20) == 4)) {
    FUN_8007f4a4(0x80111c10);
    *(undefined2 *)(param_2 + 0x108) = 1;
    *(undefined4 *)(param_1 + 0x208) = 0;
  }
  else if ((_DAT_80128f74 == 0) || (*(short *)(param_2 + 0x108) != 2)) {
    if ((_DAT_80128f74 == 0) && (*(short *)(param_2 + 0x108) == 1)) {
      *(undefined2 *)(param_2 + 0x108) = 2;
    }
  }
  else {
    *(undefined2 *)(param_2 + 0x108) = 1;
  }
  return;
}



// ================= caseD_64 @ 80049c90 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void switchD_800304d0::caseD_64(undefined4 param_1)

{
  undefined4 unaff_s0;
  undefined4 in_stack_0000002c;
  
  FUN_8004a1b8(param_1,in_stack_0000002c);
  FUN_8004a198(unaff_s0,0xf);
  _DAT_80112c74 = _DAT_80112c74 | 0x80;
  _DAT_80112c98 = 0;
  _DAT_80112df0 = 0;
  return;
}



// ================= FUN_80048024 @ 80048024 =================

void FUN_80048024(undefined4 param_1,int param_2)

{
  short sVar1;
  int iVar2;
  float fVar3;
  float fVar4;
  
  fVar4 = *(float *)(param_2 + 0x114);
  if ((*(uint *)(*(int *)(param_2 + 0x1fc) + 4) & 0x20) == 0) {
    if (*(float *)(param_2 + 0x124) <= *(float *)(param_2 + 0x1d0)) {
      fVar4 = *(float *)(param_2 + 0x1d0);
      goto LAB_80048330;
    }
    iVar2 = FUN_80048c00();
    if (iVar2 == 0) {
      FUN_800401ec(param_1,param_2,0x3e0efa35,fVar4);
      if ((double)fVar4 < DAT_800f2ad0) {
        iVar2 = FUN_80048ce0(param_1,param_2);
        if (iVar2 == 0) {
          *(undefined4 *)(param_2 + 0x20) = 10;
        }
      }
      else if ((DAT_800f2ad8 < (double)fVar4) && (iVar2 = FUN_80048ce0(param_1,param_2), iVar2 == 0)
              ) {
        *(undefined4 *)(param_2 + 0x20) = 0xb;
      }
      fVar3 = fVar4;
      if (fVar4 < 0.0) {
        fVar3 = -fVar4;
      }
      if (DAT_800f2ae0 < (double)fVar3) {
        fVar4 = *(float *)(param_2 + 0x1d0);
        goto LAB_80048330;
      }
      if ((*(short *)(param_2 + 0x108) == 2) &&
         ((double)*(float *)(param_2 + 0x124) <= DAT_800f2ae8)) {
        if (fVar4 < 0.0) {
          fVar4 = -fVar4;
        }
        if ((double)fVar4 <= DAT_800f2af0) {
          FUN_800482ec(param_1,0xc);
          fVar4 = *(float *)(param_2 + 0x1d0);
          goto LAB_80048330;
        }
      }
      iVar2 = FUN_80048c00(param_1,param_2);
      if (iVar2 == 0) {
        *(undefined4 *)(param_2 + 0x20) = 9;
      }
    }
  }
  else {
    if (*(float *)(param_2 + 0x124) <= *(float *)(param_2 + 0x1d0)) {
      fVar4 = *(float *)(param_2 + 0x1d0);
      goto LAB_80048330;
    }
    iVar2 = FUN_80048c00(param_1,param_2);
    if (iVar2 == 0) {
      FUN_800401ec(param_1,param_2,0x3e0efa35,fVar4);
      if ((double)fVar4 < DAT_800f2af8) {
        iVar2 = FUN_80048ce0(param_1,param_2);
        if (iVar2 == 0) {
          *(undefined4 *)(param_2 + 0x20) = 0xe;
          FUN_800401ec(param_1,param_2,0x3e0efa35,fVar4);
        }
      }
      else if ((DAT_800f2b00 < (double)fVar4) && (iVar2 = FUN_80048ce0(param_1,param_2), iVar2 == 0)
              ) {
        *(undefined4 *)(param_2 + 0x20) = 0xf;
        FUN_800401ec(param_1,param_2,0x3e0efa35,fVar4);
      }
      if (fVar4 < 0.0) {
        fVar4 = -fVar4;
      }
      if (DAT_800f2b08 < (double)fVar4) {
        fVar4 = *(float *)(param_2 + 0x1d0);
        goto LAB_80048330;
      }
      *(undefined4 *)(param_2 + 0x20) = 0xd;
    }
  }
  fVar4 = *(float *)(param_2 + 0x1d0);
LAB_80048330:
  if (*(float *)(param_2 + 0x124) <= fVar4) {
    fVar4 = *(float *)(param_2 + 0x110);
    if (*(int *)(param_2 + 0x20) != 8) {
      FUN_800401ec(param_1,param_2,0x3d8efa35,fVar4);
      fVar3 = fVar4;
      if (fVar4 < 0.0) {
        fVar3 = -fVar4;
      }
      if (DAT_800f2b10 < (double)fVar3) {
        iVar2 = FUN_80048ce0(param_1,param_2);
        if (iVar2 == 0) {
          *(undefined4 *)(param_2 + 0x20) = 8;
        }
      }
      else if ((double)fVar4 < DAT_800f2b18) {
        iVar2 = FUN_80048ce0(param_1,param_2);
        if (iVar2 == 0) {
          *(undefined4 *)(param_2 + 0x20) = 6;
        }
      }
      else if ((DAT_800f2b20 < (double)fVar4) && (iVar2 = FUN_80048ce0(param_1,param_2), iVar2 == 0)
              ) {
        *(undefined4 *)(param_2 + 0x20) = 7;
      }
    }
    if (fVar4 < 0.0) {
      fVar4 = -fVar4;
    }
    if ((double)fVar4 <= DAT_800f2b28) {
      sVar1 = *(short *)(param_2 + 0x108);
      if (sVar1 == 2) {
        if ((double)*(float *)(param_2 + 0x124) <= DAT_800f2b30) {
          FUN_80048b70(param_1,param_2,param_2 + 0x194,4);
        }
        else {
          FUN_80048b70(param_1,param_2,param_2 + 0x18c,4);
        }
      }
      else if (sVar1 == 3) {
        FUN_80048b70(param_1,param_2,param_2 + 0x1ac,4);
      }
      else if (sVar1 == 4) {
        FUN_800482ec(param_1,0x1b);
      }
    }
  }
  return;
}



// ================= FUN_800482ec @ 800482ec =================

void FUN_800482ec(void)

{
  short sVar1;
  int iVar2;
  int unaff_s0;
  float fVar3;
  float in_f2;
  float fVar4;
  float in_f18;
  undefined4 in_stack_00000028;
  
  if (in_f2 < in_f18) {
    in_f2 = -in_f2;
  }
  if ((double)in_f2 <= DAT_800f2b08) {
    *(undefined4 *)(unaff_s0 + 0x20) = 0xd;
    fVar4 = *(float *)(unaff_s0 + 0x1d0);
  }
  else {
    fVar4 = *(float *)(unaff_s0 + 0x1d0);
  }
  if (*(float *)(unaff_s0 + 0x124) <= fVar4) {
    fVar4 = *(float *)(unaff_s0 + 0x110);
    if (*(int *)(unaff_s0 + 0x20) != 8) {
      FUN_800401ec(in_stack_00000028,unaff_s0,0x3d8efa35,fVar4);
      fVar3 = fVar4;
      if (fVar4 < 0.0) {
        fVar3 = -fVar4;
      }
      if (DAT_800f2b10 < (double)fVar3) {
        iVar2 = FUN_80048ce0(in_stack_00000028,unaff_s0);
        if (iVar2 == 0) {
          *(undefined4 *)(unaff_s0 + 0x20) = 8;
        }
      }
      else if ((double)fVar4 < DAT_800f2b18) {
        iVar2 = FUN_80048ce0(in_stack_00000028,unaff_s0);
        if (iVar2 == 0) {
          *(undefined4 *)(unaff_s0 + 0x20) = 6;
        }
      }
      else if ((DAT_800f2b20 < (double)fVar4) &&
              (iVar2 = FUN_80048ce0(in_stack_00000028,unaff_s0), iVar2 == 0)) {
        *(undefined4 *)(unaff_s0 + 0x20) = 7;
      }
    }
    if (fVar4 < 0.0) {
      fVar4 = -fVar4;
    }
    if ((double)fVar4 <= DAT_800f2b28) {
      sVar1 = *(short *)(unaff_s0 + 0x108);
      if (sVar1 == 2) {
        if ((double)*(float *)(unaff_s0 + 0x124) <= DAT_800f2b30) {
          FUN_80048b70(in_stack_00000028,unaff_s0,unaff_s0 + 0x194,4);
        }
        else {
          FUN_80048b70(in_stack_00000028,unaff_s0,unaff_s0 + 0x18c,4);
        }
      }
      else if (sVar1 == 3) {
        FUN_80048b70(in_stack_00000028,unaff_s0,unaff_s0 + 0x1ac,4);
      }
      else if (sVar1 == 4) {
        FUN_800482ec(in_stack_00000028,0x1b);
      }
    }
  }
  return;
}



// ================= FUN_8004830c @ 8004830c =================

void FUN_8004830c(void)

{
  short sVar1;
  int in_at;
  int iVar2;
  undefined4 in_t5;
  int unaff_s0;
  float fVar3;
  float in_f2;
  float fVar4;
  undefined4 in_stack_00000028;
  
  if ((double)in_f2 <= *(double *)(in_at + 0x2b08)) {
    *(undefined4 *)(unaff_s0 + 0x20) = in_t5;
    fVar4 = *(float *)(unaff_s0 + 0x1d0);
  }
  else {
    fVar4 = *(float *)(unaff_s0 + 0x1d0);
  }
  if (*(float *)(unaff_s0 + 0x124) <= fVar4) {
    fVar4 = *(float *)(unaff_s0 + 0x110);
    if (*(int *)(unaff_s0 + 0x20) != 8) {
      FUN_800401ec(in_stack_00000028,unaff_s0,0x3d8efa35,fVar4);
      fVar3 = fVar4;
      if (fVar4 < 0.0) {
        fVar3 = -fVar4;
      }
      if (DAT_800f2b10 < (double)fVar3) {
        iVar2 = FUN_80048ce0(in_stack_00000028,unaff_s0);
        if (iVar2 == 0) {
          *(undefined4 *)(unaff_s0 + 0x20) = 8;
        }
      }
      else if ((double)fVar4 < DAT_800f2b18) {
        iVar2 = FUN_80048ce0(in_stack_00000028,unaff_s0);
        if (iVar2 == 0) {
          *(undefined4 *)(unaff_s0 + 0x20) = 6;
        }
      }
      else if ((DAT_800f2b20 < (double)fVar4) &&
              (iVar2 = FUN_80048ce0(in_stack_00000028,unaff_s0), iVar2 == 0)) {
        *(undefined4 *)(unaff_s0 + 0x20) = 7;
      }
    }
    if (fVar4 < 0.0) {
      fVar4 = -fVar4;
    }
    if ((double)fVar4 <= DAT_800f2b28) {
      sVar1 = *(short *)(unaff_s0 + 0x108);
      if (sVar1 == 2) {
        if ((double)*(float *)(unaff_s0 + 0x124) <= DAT_800f2b30) {
          FUN_80048b70(in_stack_00000028,unaff_s0,unaff_s0 + 0x194,4);
        }
        else {
          FUN_80048b70(in_stack_00000028,unaff_s0,unaff_s0 + 0x18c,4);
        }
      }
      else if (sVar1 == 3) {
        FUN_80048b70(in_stack_00000028,unaff_s0,unaff_s0 + 0x1ac,4);
      }
      else if (sVar1 == 4) {
        FUN_800482ec(in_stack_00000028,0x1b);
      }
    }
  }
  return;
}



// ================= FUN_8004837c @ 8004837c =================

void FUN_8004837c(void)

{
  short sVar1;
  int in_at;
  int iVar2;
  int unaff_s0;
  float fVar3;
  float in_f2;
  float in_f16;
  undefined4 in_stack_00000028;
  
  fVar3 = in_f2;
  if (in_f2 < in_f16) {
    fVar3 = -in_f2;
  }
  if (*(double *)(in_at + 0x2b10) < (double)fVar3) {
    iVar2 = FUN_80048ce0(in_stack_00000028,unaff_s0);
    if (iVar2 == 0) {
      *(undefined4 *)(unaff_s0 + 0x20) = 8;
    }
  }
  else if ((double)in_f2 < DAT_800f2b18) {
    iVar2 = FUN_80048ce0(in_stack_00000028,unaff_s0);
    if (iVar2 == 0) {
      *(undefined4 *)(unaff_s0 + 0x20) = 6;
    }
  }
  else if ((DAT_800f2b20 < (double)in_f2) &&
          (iVar2 = FUN_80048ce0(in_stack_00000028,unaff_s0), iVar2 == 0)) {
    *(undefined4 *)(unaff_s0 + 0x20) = 7;
  }
  if (in_f2 < 0.0) {
    in_f2 = -in_f2;
  }
  if ((double)in_f2 <= DAT_800f2b28) {
    sVar1 = *(short *)(unaff_s0 + 0x108);
    if (sVar1 == 2) {
      if ((double)*(float *)(unaff_s0 + 0x124) <= DAT_800f2b30) {
        FUN_80048b70(in_stack_00000028,unaff_s0,unaff_s0 + 0x194,4);
      }
      else {
        FUN_80048b70(in_stack_00000028,unaff_s0,unaff_s0 + 0x18c,4);
      }
    }
    else if (sVar1 == 3) {
      FUN_80048b70(in_stack_00000028,unaff_s0,unaff_s0 + 0x1ac,4);
    }
    else if (sVar1 == 4) {
      FUN_800482ec(in_stack_00000028,0x1b);
    }
  }
  return;
}



// ================= FUN_800483ec @ 800483ec =================

void FUN_800483ec(void)

{
  short sVar1;
  int in_at;
  int iVar2;
  int unaff_s0;
  undefined4 in_f1;
  undefined4 in_f0;
  float in_f2;
  uint in_fcsr;
  undefined4 in_stack_00000028;
  
  if ((in_fcsr >> 0x17 & 1) == 0) {
    if ((*(double *)(in_at + 0x2b20) < (double)CONCAT44(in_f1,in_f0)) &&
       (iVar2 = FUN_80048ce0(in_stack_00000028,unaff_s0), iVar2 == 0)) {
      *(undefined4 *)(unaff_s0 + 0x20) = 7;
    }
  }
  else {
    iVar2 = FUN_80048ce0();
    if (iVar2 == 0) {
      *(undefined4 *)(unaff_s0 + 0x20) = 6;
    }
  }
  if (in_f2 < 0.0) {
    in_f2 = -in_f2;
  }
  if ((double)in_f2 <= DAT_800f2b28) {
    sVar1 = *(short *)(unaff_s0 + 0x108);
    if (sVar1 == 2) {
      if ((double)*(float *)(unaff_s0 + 0x124) <= DAT_800f2b30) {
        FUN_80048b70(in_stack_00000028,unaff_s0,unaff_s0 + 0x194,4);
      }
      else {
        FUN_80048b70(in_stack_00000028,unaff_s0,unaff_s0 + 0x18c,4);
      }
    }
    else if (sVar1 == 3) {
      FUN_80048b70(in_stack_00000028,unaff_s0,unaff_s0 + 0x1ac,4);
    }
    else if (sVar1 == 4) {
      FUN_800482ec(in_stack_00000028,0x1b);
    }
  }
  return;
}



// ================= FUN_80048480 @ 80048480 =================

void FUN_80048480(void)

{
  short sVar1;
  int unaff_s0;
  undefined4 in_stack_00000028;
  
  sVar1 = *(short *)(unaff_s0 + 0x108);
  if (sVar1 == 2) {
    if ((double)*(float *)(unaff_s0 + 0x124) <= DAT_800f2b30) {
      FUN_80048b70(in_stack_00000028,unaff_s0,unaff_s0 + 0x194,4);
    }
    else {
      FUN_80048b70(in_stack_00000028,unaff_s0,unaff_s0 + 0x18c,4);
    }
  }
  else if (sVar1 == 3) {
    FUN_80048b70(in_stack_00000028,unaff_s0,unaff_s0 + 0x1ac,4);
  }
  else if (sVar1 == 4) {
    FUN_800482ec(in_stack_00000028,0x1b);
  }
  return;
}



// ================= FUN_80048534 @ 80048534 =================

void FUN_80048534(int param_1)

{
  int iVar1;
  float fVar2;
  
  iVar1 = *(int *)(param_1 + 0x140) + -5;
  fVar2 = (float)iVar1;
  if (iVar1 < 0) {
    fVar2 = fVar2 + 4.2949673e+09;
  }
  if (fVar2 <= *(float *)(param_1 + 0x144)) {
    FUN_800482ec(param_1,9);
  }
  return;
}



// ================= FUN_80048590 @ 80048590 =================

void FUN_80048590(int param_1)

{
  int iVar1;
  float fVar2;
  
  iVar1 = *(int *)(param_1 + 0x140) + -5;
  fVar2 = (float)iVar1;
  if (iVar1 < 0) {
    fVar2 = fVar2 + 4.2949673e+09;
  }
  if (fVar2 <= *(float *)(param_1 + 0x144)) {
    FUN_800482ec(param_1,4);
  }
  return;
}



// ================= FUN_800485ec @ 800485ec =================

void FUN_800485ec(int param_1)

{
  int iVar1;
  float fVar2;
  
  iVar1 = *(int *)(param_1 + 0x140) + -5;
  fVar2 = (float)iVar1;
  if (iVar1 < 0) {
    fVar2 = fVar2 + 4.2949673e+09;
  }
  if (fVar2 <= *(float *)(param_1 + 0x144)) {
    FUN_800482ec(param_1,4);
  }
  return;
}



// ================= FUN_80048648 @ 80048648 =================

void FUN_80048648(undefined4 param_1,int param_2,int param_3)

{
  if (*(int *)(param_2 + 0x48) == 1) {
    FUN_800482ec(param_1,param_3 + 1);
  }
  else {
    *(int *)(param_2 + 0x20) = param_3;
  }
  return;
}



// ================= FUN_80048684 @ 80048684 =================

void FUN_80048684(undefined4 param_1,undefined4 param_2)

{
  FUN_80049548(param_1,param_2,0x13);
  return;
}



// ================= FUN_800486a4 @ 800486a4 =================

void FUN_800486a4(undefined4 param_1,undefined4 param_2)

{
  FUN_80049548(param_1,param_2,0x16);
  return;
}



// ================= FUN_800486c4 @ 800486c4 =================

void FUN_800486c4(undefined4 param_1,int param_2)

{
  int iVar1;
  
  iVar1 = *(int *)(param_2 + 0x20);
  if (iVar1 == 0x13) {
    FUN_800402a8(param_1,param_2,0x3e0efa35);
    iVar1 = *(int *)(param_2 + 0x20);
  }
  if (iVar1 == 0x16) {
    FUN_800402a8(param_1,param_2,0x3d567750);
  }
  if (*(int *)(param_2 + 0x48) <= *(int *)(param_2 + 0x3c)) {
    FUN_800482ec(param_1,*(int *)(param_2 + 0x20) + 2);
  }
  return;
}



// ================= FUN_80048750 @ 80048750 =================

void FUN_80048750(int param_1,int param_2)

{
  int iVar1;
  float fVar2;
  
  iVar1 = *(int *)(param_1 + 0x140) + -5;
  fVar2 = (float)iVar1;
  if (iVar1 < 0) {
    fVar2 = fVar2 + 4.2949673e+09;
  }
  if (fVar2 <= *(float *)(param_1 + 0x144)) {
    FUN_800482ec(param_1,*(int *)(param_2 + 0x20) + 1);
  }
  return;
}



// ================= FUN_800487b0 @ 800487b0 =================

void FUN_800487b0(int param_1)

{
  int iVar1;
  float fVar2;
  
  iVar1 = *(int *)(param_1 + 0x140) + -5;
  fVar2 = (float)iVar1;
  if (iVar1 < 0) {
    fVar2 = fVar2 + 4.2949673e+09;
  }
  if (fVar2 <= *(float *)(param_1 + 0x144)) {
    FUN_800482ec(param_1,4);
  }
  return;
}



// ================= FUN_8004880c @ 8004880c =================

void FUN_8004880c(int param_1,int param_2)

{
  int iVar1;
  float fVar2;
  
  if (*(short *)(param_2 + 0x108) == 4) {
    FUN_800721b0(param_1,*(float *)(param_2 + 0x110) / 32.0);
  }
  if (*(int *)(param_2 + 0x1d8) == 0) {
    *(undefined4 *)(param_2 + 0x1d8) = *(undefined4 *)(param_2 + 0x1d4);
    iVar1 = *(int *)(param_2 + 0x1d4);
  }
  else {
    iVar1 = *(int *)(param_2 + 0x1d4);
  }
  if ((iVar1 == 0) || (*(int *)(param_2 + 0x1d8) != iVar1)) {
    FUN_800482ec(param_1,0x1e);
  }
  else {
    fVar2 = (float)FUN_80071d34(param_1,*(undefined4 *)(iVar1 + 0x24));
    if (DAT_800f2b38 <= (double)fVar2) {
      iVar1 = *(int *)(param_1 + 0x140) + -5;
      fVar2 = (float)iVar1;
      if (iVar1 < 0) {
        fVar2 = fVar2 + 4.2949673e+09;
      }
      if (*(float *)(param_1 + 0x144) < fVar2) {
        return;
      }
    }
    FUN_80048b70(param_1,param_2,param_2 + 0x1b4,0x1c);
  }
  return;
}



// ================= FUN_80048904 @ 80048904 =================

void FUN_80048904(void)

{
  FUN_80048b70();
  return;
}



// ================= FUN_80048924 @ 80048924 =================

void FUN_80048924(undefined4 param_1,int param_2)

{
  if (*(int *)(param_2 + 0x48) <= *(int *)(param_2 + 0x3c)) {
    if ((*(int *)(param_2 + 0x1d4) == 0) || (*(int *)(param_2 + 0x1d8) != *(int *)(param_2 + 0x1d4))
       ) {
      FUN_800482ec(param_1,0x1e);
    }
    else {
      FUN_80048b70(param_1,param_2,param_2 + 0x1b4,0x1c);
    }
  }
  return;
}



// ================= FUN_80048984 @ 80048984 =================

void FUN_80048984(undefined4 param_1,int param_2)

{
  undefined4 uVar1;
  
  *(undefined4 *)(param_2 + 0x20) = 0x1e;
  uVar1 = FUN_80040d90(0x41f00000,0x42700000);
  *(undefined4 *)(param_2 + 0x1e0) = uVar1;
  return;
}



// ================= FUN_800489c8 @ 800489c8 =================

void FUN_800489c8(int param_1,int param_2)

{
  int iVar1;
  float fVar2;
  
  iVar1 = *(int *)(param_1 + 0x140) + -5;
  fVar2 = (float)iVar1;
  if (iVar1 < 0) {
    fVar2 = fVar2 + 4.2949673e+09;
  }
  if (fVar2 <= *(float *)(param_1 + 0x144)) {
    *(undefined4 *)(param_2 + 0x1d8) = 0;
    FUN_800482ec(param_1,4);
  }
  return;
}



// ================= FUN_80048a24 @ 80048a24 =================

void FUN_80048a24(int param_1)

{
  int iVar1;
  float fVar2;
  
  iVar1 = *(int *)(param_1 + 0x140) + -5;
  fVar2 = (float)iVar1;
  if (iVar1 < 0) {
    fVar2 = fVar2 + 4.2949673e+09;
  }
  if (fVar2 <= *(float *)(param_1 + 0x144)) {
    FUN_800482ec(param_1,0x20);
  }
  return;
}



// ================= FUN_80048a80 @ 80048a80 =================

void FUN_80048a80(int param_1)

{
  int iVar1;
  float fVar2;
  
  iVar1 = *(int *)(param_1 + 0x140) + -5;
  fVar2 = (float)iVar1;
  if (iVar1 < 0) {
    fVar2 = fVar2 + 4.2949673e+09;
  }
  if (fVar2 <= *(float *)(param_1 + 0x144)) {
    FUN_800482ec(param_1,0x21);
  }
  return;
}



// ================= FUN_80048adc @ 80048adc =================

void FUN_80048adc(int param_1,int param_2)

{
  int iVar1;
  float fVar2;
  
  if (*(short *)(*(int *)(param_2 + 0x188) + 10) + -1 <= *(int *)(param_2 + 0x3c)) {
    iVar1 = *(int *)(param_1 + 0x140) + -5;
    fVar2 = (float)iVar1;
    if (iVar1 < 0) {
      fVar2 = fVar2 + 4.2949673e+09;
    }
    if (fVar2 <= *(float *)(param_1 + 0x144)) {
      FUN_800482ec(param_1,4);
    }
  }
  return;
}



// ================= FUN_80048b50 @ 80048b50 =================

void FUN_80048b50(int param_1)

{
  int iVar1;
  float fVar2;
  
  iVar1 = *(int *)(param_1 + 0x140) + -5;
  fVar2 = (float)iVar1;
  if (iVar1 < 0) {
    fVar2 = fVar2 + 4.2949673e+09;
  }
  if (fVar2 <= *(float *)(param_1 + 0x144)) {
    FUN_800482ec(param_1,4);
  }
  return;
}



// ================= FUN_80048b70 @ 80048b70 =================

void FUN_80048b70(undefined4 param_1)

{
  float in_at;
  int in_t7;
  float in_f4;
  int in_f6;
  float fVar1;
  
  fVar1 = (float)in_f6;
  if (in_t7 < 0) {
    fVar1 = fVar1 + in_at;
  }
  if (fVar1 <= in_f4) {
    FUN_800482ec(param_1,4);
  }
  return;
}



// ================= FUN_80048bac @ 80048bac =================

void FUN_80048bac(undefined4 param_1,int param_2)

{
  float fVar1;
  
  if ((DAT_800b6b98 & 7) == 0) {
    FUN_8003ff64(param_1,(int)*(char *)(*(int *)(param_2 + 0x1fc) + 2));
  }
  if ((DAT_800b6b98 + 2 & 7) == 0) {
    FUN_8003ff64(param_1,(int)*(char *)(*(int *)(param_2 + 0x1fc) + 3));
    fVar1 = *(float *)(param_2 + 0xd0);
  }
  else {
    fVar1 = *(float *)(param_2 + 0xd0);
  }
  *(float *)(param_2 + 0xd0) = (float)((double)fVar1 + DAT_800f2b40);
  if (30.0 <= *(float *)(param_2 + 0x2c)) {
    FUN_800482ec(param_1,0x27);
  }
  return;
}



// ================= FUN_80048c00 @ 80048c00 =================

void FUN_80048c00(undefined4 param_1,undefined4 param_2,int param_3)

{
  int in_t0;
  undefined4 in_stack_00000018;
  int iStack0000001c;
  
  iStack0000001c = param_3;
  FUN_8003ff64(param_1,(int)*(char *)(in_t0 + 3));
  *(float *)(iStack0000001c + 0xd0) =
       (float)((double)*(float *)(iStack0000001c + 0xd0) + DAT_800f2b40);
  if (30.0 <= *(float *)(iStack0000001c + 0x2c)) {
    FUN_800482ec(in_stack_00000018,0x27);
  }
  return;
}



// ================= FUN_80048c60 @ 80048c60 =================

void FUN_80048c60(int param_1)

{
  int iVar1;
  float fVar2;
  
  iVar1 = *(int *)(param_1 + 0x140) + -5;
  fVar2 = (float)iVar1;
  if (iVar1 < 0) {
    fVar2 = fVar2 + 4.2949673e+09;
  }
  if (fVar2 <= *(float *)(param_1 + 0x144)) {
    FUN_800482ec(param_1,4);
  }
  return;
}



// ================= FUN_80048ce0 @ 80048ce0 =================

void FUN_80048ce0(void)

{
  return;
}



// ================= FUN_80048ce8 @ 80048ce8 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_80048ce8(undefined4 param_1,int param_2)

{
  *(undefined4 *)(param_2 + 0x20) = 0x28;
  _DAT_80112c74 = _DAT_80112c74 | 0x4000;
  _DAT_80111a88 = 0;
  _DAT_80112df0 = param_1;
  FUN_8003988c(0x80112cb8,0x100);
  return;
}



// ================= FUN_80048d7c @ 80048d7c =================

void FUN_80048d7c(void)

{
  int in_t8;
  
                    /* WARNING: Could not recover jumptable at 0x80048d88. Too many branches */
                    /* WARNING: Treating indirect jump as call */
  (**(code **)(&DAT_800f2b48 + in_t8))();
  return;
}



// ================= FUN_80048e00 @ 80048e00 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

undefined4 FUN_80048e00(int param_1)

{
  FUN_8003f860(0x80127a00);
  _DAT_80127b68 = 0x80049f34;
  _DAT_80127b70 = &DAT_800bce40;
  _DAT_80127b2c = 0;
  _DAT_80127b30 = 0;
  _DAT_80127b88 = s_do_you_wish_to_800bd05c;
  FUN_80049e74(param_1,0x80127a00);
  _DAT_80127a20 = 0;
  _DAT_80127ad0 = 0;
  _DAT_80127a48 = 1;
  _DAT_80127acc = 0x3f800000;
  _DAT_80127b08 = 0;
  _DAT_80127b0a = 0;
  _DAT_80127b80 = FUN_8004b520;
  *(undefined4 *)(param_1 + 0x208) = 1;
  FUN_80049e2c(0x80127a50);
  *(undefined2 *)(param_1 + 0x1dc) = 1000;
  _DAT_80127b94 = 0;
  _DAT_80127b90 = 0;
  _DAT_80127b8c = 0;
  _DAT_80127b98 = 0;
  _DAT_80127b9c = 0;
  _DAT_80127ba0 = 0;
  _DAT_80127ba4 = 0x41f00000;
  return 0x80127a00;
}



// ================= FUN_80049034 @ 80049034 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_80049034(int param_1,int param_2)

{
  bool bVar1;
  int iVar2;
  undefined4 uVar3;
  int *piVar4;
  code *pcVar5;
  uint uVar6;
  undefined4 local_c;
  undefined4 local_8;
  undefined4 local_4;
  
  iVar2 = 10;
  bVar1 = *(int *)(param_2 + 0x14) < 10;
  while ((bVar1 || (iVar2 <= *(int *)(param_2 + 0x18)))) {
    iVar2 = iVar2 + 10;
    if (iVar2 == 0x6e) goto LAB_800490b8;
    bVar1 = *(int *)(param_2 + 0x14) < iVar2;
  }
  FUN_80063b88(param_1,*(undefined4 *)(param_1 + 4),*(undefined4 *)(param_1 + 8),
               *(undefined4 *)(param_1 + 0xc),DAT_800f2c04);
LAB_800490b8:
  *(float *)(param_2 + 0x1a4) = *(float *)(param_2 + 0x1a4) - DAT_800b6ba0;
  if (*(float *)(param_2 + 0x1a4) < 0.0) {
    *(undefined4 *)(param_2 + 0x1a4) = 0;
  }
  if ((10 < DAT_800b6b98) && ((_DAT_80112c74 & 0x40) == 0)) {
    local_4 = 0;
    local_8 = 0;
    local_c = 0;
    _DAT_80112c74 = _DAT_80112c74 | 0x40;
    uVar3 = FUN_8002e2d0(0x800fa468,&local_c);
    FUN_80035ac4(0x8010e6e8,0x1bb,local_c,local_8,local_4,local_c,local_8,local_4,uVar3,0);
  }
  FUN_80049e84(param_1,param_2);
  FUN_8004a330(param_1,param_2);
  if (*(short *)(param_1 + 0x1dc) < 1) {
    if (*(int *)(param_2 + 0x20) == 0x19) {
      uVar6 = *(uint *)(param_2 + 0x34);
    }
    else {
      FUN_8004a198(param_1,0x19);
      uVar6 = *(uint *)(param_2 + 0x34);
    }
  }
  else {
    uVar6 = *(uint *)(param_2 + 0x34);
  }
  if ((uVar6 & 0x200) == 0) {
    *(undefined4 *)(param_2 + 0x198) = 0;
  }
  else {
    *(float *)(param_2 + 0x198) = *(float *)(param_2 + 0x198) + DAT_800b6ba0;
  }
  if ((-1 < *(int *)(param_2 + 0x20)) &&
     (pcVar5 = *(code **)(*(int *)(param_2 + 0x170) + *(int *)(param_2 + 0x20) * 0x14 + 4),
     pcVar5 != (code *)0x0)) {
    (*pcVar5)(param_1,param_2);
  }
  FUN_8004a76c(param_1,param_2);
  piVar4 = *(int **)(param_2 + 0x188);
  if (*(int *)(param_2 + 0x18) < *piVar4) {
    *(int *)(param_2 + 0x4c) = *(int *)(param_2 + 0x4c) + 1;
    *(int **)(param_2 + 0x188) = piVar4 + 8;
    FUN_80049e74(param_1,param_2);
    iVar2 = *(int *)(*(int *)(param_2 + 0x188) + 4);
  }
  else {
    iVar2 = piVar4[1];
  }
  *(int *)(param_2 + 0xcc) = iVar2;
  return;
}



// ================= FUN_80049298 @ 80049298 =================

void FUN_80049298(void)

{
  FUN_8003fb48();
  return;
}



// ================= FUN_800492b8 @ 800492b8 =================

void FUN_800492b8(int param_1)

{
                    /* WARNING: Subroutine does not return */
  FUN_8009e850((float)((double)*(float *)(param_1 + 100) + DAT_800f2c08));
}



// ================= FUN_80049430 @ 80049430 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_80049430(undefined4 param_1,int param_2)

{
  short sVar1;
  int iVar2;
  undefined4 *puVar3;
  undefined4 *puVar4;
  float fVar5;
  undefined4 uVar6;
  undefined4 local_1c;
  undefined4 local_18;
  undefined4 local_14;
  
  iVar2 = _DAT_801020bc;
  puVar4 = (undefined4 *)(_DAT_801020bc + 4);
  sVar1 = *(short *)(param_2 + 0x108);
  if (sVar1 == 0) {
    *(float *)(param_2 + 0x10c) = *(float *)(param_2 + 0x10c) + DAT_800b6ba0;
    if (300.0 < *(float *)(param_2 + 0x10c)) {
      *(short *)(param_2 + 0x10a) = *(short *)(param_2 + 0x10a) + 1;
      *(float *)(param_2 + 0x10c) = *(float *)(param_2 + 0x10c) - 300.0;
      *(ushort *)(param_2 + 0x10a) = *(ushort *)(param_2 + 0x10a) & 7;
    }
                    /* WARNING: Subroutine does not return */
    FUN_8009e850();
  }
  if (sVar1 == 1) {
                    /* WARNING: Subroutine does not return */
    FUN_8009e850(0);
  }
  if (sVar1 == 2) {
                    /* WARNING: Subroutine does not return */
    FUN_8009e850();
  }
  puVar3 = (undefined4 *)(param_2 + 0x118);
  *puVar3 = local_1c;
  *(undefined4 *)(param_2 + 0x11c) = local_18;
  *(undefined4 *)(param_2 + 0x120) = local_14;
  fVar5 = (float)FUN_8005f3ec(param_1,local_1c);
  *(float *)(param_2 + 0x128) = fVar5;
  if (fVar5 != 0.0) {
                    /* WARNING: Subroutine does not return */
    FUN_8009e840(*(undefined4 *)(param_2 + 0x128));
  }
  *(undefined4 *)(param_2 + 0x124) = 0;
  if (_DAT_80128f74 == 0) {
    uVar6 = FUN_80074860(param_1,*puVar3,*(undefined4 *)(param_2 + 0x11c),
                         *(undefined4 *)(param_2 + 0x120),0,0x3fc00000);
    *(undefined4 *)(param_2 + 0x114) = uVar6;
  }
  else {
    uVar6 = FUN_80074860(param_1,*puVar3,*(undefined4 *)(param_2 + 0x11c),
                         *(undefined4 *)(param_2 + 0x120),iVar2,0x3fc00000);
    *(undefined4 *)(param_2 + 0x114) = uVar6;
  }
  uVar6 = FUN_80071e44(param_1,*puVar4);
  *(undefined4 *)(param_2 + 0x110) = uVar6;
  return;
}



// ================= FUN_80049548 @ 80049548 =================

void FUN_80049548(void)

{
                    /* WARNING: Subroutine does not return */
  FUN_8009e850();
}



// ================= FUN_80049848 @ 80049848 =================

void FUN_80049848(undefined4 param_1,undefined4 param_2)

{
  FUN_80040158(param_1,param_2,0x3e32b8c2);
  return;
}



// ================= FUN_8004986c @ 8004986c =================

void FUN_8004986c(undefined4 param_1,int param_2)

{
  int iVar1;
  uint uVar2;
  
  *(float *)(param_2 + 400) = *(float *)(param_2 + 400) - DAT_800b6ba0;
  if (*(float *)(param_2 + 400) < 0.0) {
    uVar2 = *(uint *)(param_2 + 0x18c) ^ 1;
    *(uint *)(param_2 + 0x18c) = uVar2;
    if (uVar2 == 0) {
      *(undefined4 *)(param_2 + 400) = *(undefined4 *)(*(int *)(param_2 + 0x188) + 0x10);
    }
    else {
      *(undefined4 *)(param_2 + 400) = *(undefined4 *)(*(int *)(param_2 + 0x188) + 8);
    }
    iVar1 = *(int *)(param_2 + 0x34);
  }
  else {
    iVar1 = *(int *)(param_2 + 0x34);
  }
  if ((((iVar1 << 10 < 0) && (*(int *)(param_2 + 0x18c) != 0)) &&
      (*(short *)(param_2 + 0x194) = *(short *)(param_2 + 0x194) + 1,
      *(short *)(*(int *)(param_2 + 0x188) + 0xc) <= *(short *)(param_2 + 0x194))) &&
     (iVar1 = FUN_8004a748(), iVar1 != 0)) {
    *(undefined2 *)(param_2 + 0x194) = 0;
    if (*(float *)(param_2 + 0x148) < 0.0) {
      FUN_8004a198(param_1,0x11);
    }
    else {
      FUN_8004a198(param_1,0x12);
    }
  }
  return;
}



// ================= FUN_80049968 @ 80049968 =================

bool FUN_80049968(undefined4 param_1,int param_2)

{
  int iVar1;
  
  if (*(short *)(param_2 + 0x108) != 1) {
    return false;
  }
  if ((*(uint *)(param_2 + 0x34) & 0x100) == 0) {
    if ((*(uint *)(param_2 + 0x34) & 0x200) != 0) {
      *(float *)(param_2 + 0x19c) = *(float *)(param_2 + 0x19c) + DAT_800b6ba0;
    }
  }
  else {
    *(float *)(param_2 + 0x19c) = *(float *)(param_2 + 0x19c) + DAT_800b6ba0 * 2.0;
  }
  if (*(float *)(*(int *)(param_2 + 0x188) + 0x18) < *(float *)(param_2 + 0x19c)) {
    *(undefined4 *)(param_2 + 0x19c) = 0;
    if ((*(uint *)(param_2 + 0x34) & 0x100) == 0) {
      if ((*(uint *)(param_2 + 0x34) & 0x200) == 0) {
        iVar1 = *(int *)(param_2 + 0x20);
        goto LAB_80049a30;
      }
      FUN_8004b280();
    }
    else {
      FUN_8004b148();
    }
    iVar1 = *(int *)(param_2 + 0x20);
  }
  else {
    iVar1 = *(int *)(param_2 + 0x20);
  }
LAB_80049a30:
  return iVar1 != *(int *)(param_2 + 0x24);
}



// ================= FUN_80049a4c @ 80049a4c =================

/* WARNING: Instruction at (ram,0x80049b30) overlaps instruction at (ram,0x80049b2c)
    */
/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_80049a4c(int param_1,int param_2)

{
  int iVar1;
  int iVar2;
  undefined4 uVar3;
  undefined4 local_14;
  undefined4 local_10;
  undefined4 local_c;
  undefined4 local_8 [2];
  
  iVar1 = _DAT_801020bc;
  iVar2 = FUN_8001ba74(_DAT_801020bc);
  if ((iVar2 != 0) && (_DAT_80135cf8 != 0)) {
    if (((double)(*(float *)(iVar1 + 4) * *(float *)(iVar1 + 4) +
                 *(float *)(iVar1 + 0xc) * *(float *)(iVar1 + 0xc)) < DAT_800f2c58) &&
       (((iVar2 = FUN_80040694(param_1,0x4319999a,0x40490fdb,local_8,&local_14), iVar2 == 0 ||
         (iVar2 = FUN_80040694(param_1,0x4319999a,0x3fc90fdb,local_8,&local_14), iVar2 == 0)) ||
        (iVar2 = FUN_80040694(param_1,0x4319999a,0xbfc90fdb,local_8,&local_14), iVar2 == 0)))) {
      *(undefined4 *)(param_1 + 4) = local_14;
      *(undefined4 *)(param_1 + 8) = local_10;
      *(undefined4 *)(param_1 + 0xc) = local_c;
      *(undefined4 *)(param_1 + 0x14) = local_8[0];
      uVar3 = FUN_80071e44(param_1,*(undefined4 *)(iVar1 + 4));
      FUN_800721b0(param_1,uVar3);
      _DAT_80111a88 = 1;
      _DAT_80112df0 = param_1;
      *(undefined4 *)(param_2 + 0x1a4) = 0x41b40000;
      FUN_8004a198(param_1,1);
      FUN_8003988c(0x80112cb8,0x10);
    }
  }
  return;
}



// ================= FUN_80049bdc @ 80049bdc =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_80049bdc(int param_1,int param_2)

{
  int iVar1;
  undefined4 uVar2;
  float fVar3;
  
  if (*(float *)(param_2 + 0x1a4) <= 0.0) {
    FUN_80063b88(param_1,*(undefined4 *)(param_1 + 4),*(undefined4 *)(param_1 + 8),
                 *(undefined4 *)(param_1 + 0xc),DAT_800f2c60);
    uVar2 = FUN_80040d90(0x42f00000,0x43340000);
    *(undefined4 *)(param_2 + 0x1a4) = uVar2;
    iVar1 = *(int *)(param_1 + 0x140);
  }
  else {
    iVar1 = *(int *)(param_1 + 0x140);
  }
  fVar3 = (float)(iVar1 + -5);
  if (iVar1 + -5 < 0) {
    fVar3 = fVar3 + 4.2949673e+09;
  }
  if (fVar3 <= *(float *)(param_1 + 0x144)) {
    FUN_8004a1b8(param_1,param_2);
    FUN_8004a198(param_1,0xf);
    _DAT_80112c74 = _DAT_80112c74 | 0x80;
    _DAT_80112c98 = 0;
    _DAT_80112df0 = 0;
  }
  return;
}



// ================= FUN_80049c60 @ 80049c60 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_80049c60(void)

{
  int in_t0;
  undefined4 unaff_s0;
  float in_f10;
  float fVar1;
  undefined4 in_stack_0000002c;
  
  fVar1 = (float)(in_t0 + -5);
  if (in_t0 + -5 < 0) {
    fVar1 = fVar1 + 4.2949673e+09;
  }
  if (fVar1 <= in_f10) {
    FUN_8004a1b8(unaff_s0,in_stack_0000002c);
    FUN_8004a198(unaff_s0,0xf);
    _DAT_80112c74 = _DAT_80112c74 | 0x80;
    _DAT_80112c98 = 0;
    _DAT_80112df0 = 0;
  }
  return;
}



// ================= FUN_80049d08 @ 80049d08 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_80049d08(undefined4 param_1,int param_2)

{
  int iVar1;
  double dVar2;
  float fVar3;
  float local_8;
  
  fVar3 = *(float *)(param_2 + 0x114);
  if (_DAT_80128f74 == 0) {
    local_8 = DAT_800f2c68;
  }
  else {
    local_8 = DAT_800f2c64;
  }
  if ((DAT_800f2c70 < (double)*(float *)(param_2 + 0x124)) ||
     ((*(uint *)(param_2 + 0x34) & 0x200) != 0)) {
    iVar1 = FUN_8004a868(param_1);
    if (iVar1 == 0) {
      if (*(int *)(param_2 + 0x20) != 0xe) {
        FUN_800401ec(param_1,param_2,0x3e567750,fVar3);
        dVar2 = (double)fVar3;
        if (dVar2 < DAT_800f2c78) {
          *(undefined4 *)(param_2 + 0x20) = 0xe;
        }
        else if (dVar2 < DAT_800f2c80) {
          *(undefined4 *)(param_2 + 0x20) = 0xf;
        }
        else if (DAT_800f2c88 < dVar2) {
          *(undefined4 *)(param_2 + 0x20) = 0x10;
        }
      }
      if (fVar3 < 0.0) {
        fVar3 = -fVar3;
      }
      if ((double)fVar3 <= DAT_800f2c90) {
        *(undefined4 *)(param_2 + 0x20) = 0xd;
      }
    }
  }
  else if ((local_8 < *(float *)(param_2 + 0x124)) && (iVar1 = FUN_8004a868(param_1), iVar1 == 0)) {
    if (*(int *)(param_2 + 0x20) != 10) {
      FUN_800401ec(param_1,param_2,0x3dd67750,fVar3);
      dVar2 = (double)fVar3;
      if (dVar2 < DAT_800f2c98) {
        *(undefined4 *)(param_2 + 0x20) = 10;
      }
      else if (dVar2 < DAT_800f2ca0) {
        *(undefined4 *)(param_2 + 0x20) = 0xb;
      }
      else if (DAT_800f2ca8 < dVar2) {
        *(undefined4 *)(param_2 + 0x20) = 0xc;
      }
    }
    if (fVar3 < 0.0) {
      fVar3 = -fVar3;
    }
    if ((double)fVar3 <= DAT_800f2cb0) {
      *(undefined4 *)(param_2 + 0x20) = 9;
    }
  }
  if (*(float *)(param_2 + 0x124) <= local_8) {
    fVar3 = *(float *)(param_2 + 0x110);
    if (*(int *)(param_2 + 0x20) != 5) {
      dVar2 = (double)fVar3;
      if (dVar2 < DAT_800f2cb8) {
        *(undefined4 *)(param_2 + 0x20) = 5;
      }
      else if (dVar2 < DAT_800f2cc0) {
        *(undefined4 *)(param_2 + 0x20) = 6;
      }
      else if (DAT_800f2cc8 < dVar2) {
        *(undefined4 *)(param_2 + 0x20) = 7;
      }
    }
    if (fVar3 < 0.0) {
      fVar3 = -fVar3;
    }
    if (((double)fVar3 <= DAT_800f2cd0) &&
       (*(undefined4 *)(param_2 + 0x20) = 4, *(short *)(param_2 + 0x108) != 0)) {
      FUN_8004b0a4(param_1);
    }
  }
  return;
}



// ================= FUN_80049e2c @ 80049e2c =================

void FUN_80049e2c(undefined4 param_1,int param_2)

{
  double dVar1;
  float in_f2;
  float fVar2;
  float in_f6;
  float in_stack_00000018;
  undefined4 in_stack_00000020;
  
  if (in_f2 < in_f6) {
    in_f2 = -in_f2;
  }
  if ((double)in_f2 <= DAT_800f2c90) {
    *(undefined4 *)(param_2 + 0x20) = 0xd;
  }
  if (*(float *)(param_2 + 0x124) <= in_stack_00000018) {
    fVar2 = *(float *)(param_2 + 0x110);
    if (*(int *)(param_2 + 0x20) != 5) {
      dVar1 = (double)fVar2;
      if (dVar1 < DAT_800f2cb8) {
        *(undefined4 *)(param_2 + 0x20) = 5;
      }
      else if (dVar1 < DAT_800f2cc0) {
        *(undefined4 *)(param_2 + 0x20) = 6;
      }
      else if (DAT_800f2cc8 < dVar1) {
        *(undefined4 *)(param_2 + 0x20) = 7;
      }
    }
    if (fVar2 < 0.0) {
      fVar2 = -fVar2;
    }
    if (((double)fVar2 <= DAT_800f2cd0) &&
       (*(undefined4 *)(param_2 + 0x20) = 4, *(short *)(param_2 + 0x108) != 0)) {
      FUN_8004b0a4(in_stack_00000020);
    }
  }
  return;
}



// ================= FUN_80049e74 @ 80049e74 =================

void FUN_80049e74(undefined4 param_1,int param_2)

{
  int iVar1;
  double dVar2;
  float in_f2;
  float fVar3;
  uint in_fcsr;
  float in_stack_00000018;
  undefined4 in_stack_00000020;
  
  if (((in_fcsr >> 0x17 & 1) != 0) && (iVar1 = FUN_8004a868(in_stack_00000020), iVar1 == 0)) {
    if (*(int *)(param_2 + 0x20) != 10) {
      FUN_800401ec(in_stack_00000020,param_2,0x3dd67750,in_f2);
      dVar2 = (double)in_f2;
      if (dVar2 < DAT_800f2c98) {
        *(undefined4 *)(param_2 + 0x20) = 10;
      }
      else if (dVar2 < DAT_800f2ca0) {
        *(undefined4 *)(param_2 + 0x20) = 0xb;
      }
      else if (DAT_800f2ca8 < dVar2) {
        *(undefined4 *)(param_2 + 0x20) = 0xc;
      }
    }
    if (in_f2 < 0.0) {
      in_f2 = -in_f2;
    }
    if ((double)in_f2 <= DAT_800f2cb0) {
      *(undefined4 *)(param_2 + 0x20) = 9;
    }
  }
  if (*(float *)(param_2 + 0x124) <= in_stack_00000018) {
    fVar3 = *(float *)(param_2 + 0x110);
    if (*(int *)(param_2 + 0x20) != 5) {
      dVar2 = (double)fVar3;
      if (dVar2 < DAT_800f2cb8) {
        *(undefined4 *)(param_2 + 0x20) = 5;
      }
      else if (dVar2 < DAT_800f2cc0) {
        *(undefined4 *)(param_2 + 0x20) = 6;
      }
      else if (DAT_800f2cc8 < dVar2) {
        *(undefined4 *)(param_2 + 0x20) = 7;
      }
    }
    if (fVar3 < 0.0) {
      fVar3 = -fVar3;
    }
    if (((double)fVar3 <= DAT_800f2cd0) &&
       (*(undefined4 *)(param_2 + 0x20) = 4, *(short *)(param_2 + 0x108) != 0)) {
      FUN_8004b0a4(in_stack_00000020);
    }
  }
  return;
}



// ================= FUN_80049e84 @ 80049e84 =================

void FUN_80049e84(void)

{
  int iVar1;
  double dVar2;
  float in_f2;
  float fVar3;
  float in_stack_00000018;
  float fStack0000001c;
  undefined4 in_stack_00000020;
  int in_stack_00000024;
  
  fStack0000001c = in_f2;
  iVar1 = FUN_8004a868();
  if (iVar1 == 0) {
    if (*(int *)(in_stack_00000024 + 0x20) != 10) {
      FUN_800401ec(in_stack_00000020,in_stack_00000024,0x3dd67750,fStack0000001c);
      dVar2 = (double)fStack0000001c;
      if (dVar2 < DAT_800f2c98) {
        *(undefined4 *)(in_stack_00000024 + 0x20) = 10;
      }
      else if (dVar2 < DAT_800f2ca0) {
        *(undefined4 *)(in_stack_00000024 + 0x20) = 0xb;
      }
      else if (DAT_800f2ca8 < dVar2) {
        *(undefined4 *)(in_stack_00000024 + 0x20) = 0xc;
      }
    }
    if (fStack0000001c < 0.0) {
      fStack0000001c = -fStack0000001c;
    }
    if ((double)fStack0000001c <= DAT_800f2cb0) {
      *(undefined4 *)(in_stack_00000024 + 0x20) = 9;
    }
  }
  if (*(float *)(in_stack_00000024 + 0x124) <= in_stack_00000018) {
    fVar3 = *(float *)(in_stack_00000024 + 0x110);
    if (*(int *)(in_stack_00000024 + 0x20) != 5) {
      dVar2 = (double)fVar3;
      if (dVar2 < DAT_800f2cb8) {
        *(undefined4 *)(in_stack_00000024 + 0x20) = 5;
      }
      else if (dVar2 < DAT_800f2cc0) {
        *(undefined4 *)(in_stack_00000024 + 0x20) = 6;
      }
      else if (DAT_800f2cc8 < dVar2) {
        *(undefined4 *)(in_stack_00000024 + 0x20) = 7;
      }
    }
    if (fVar3 < 0.0) {
      fVar3 = -fVar3;
    }
    if (((double)fVar3 <= DAT_800f2cd0) &&
       (*(undefined4 *)(in_stack_00000024 + 0x20) = 4, *(short *)(in_stack_00000024 + 0x108) != 0))
    {
      FUN_8004b0a4(in_stack_00000020);
    }
  }
  return;
}



// ================= FUN_8004a068 @ 8004a068 =================

void FUN_8004a068(int param_1)

{
  int iVar1;
  float fVar2;
  
  iVar1 = *(int *)(param_1 + 0x140) + -5;
  fVar2 = (float)iVar1;
  if (iVar1 < 0) {
    fVar2 = fVar2 + 4.2949673e+09;
  }
  if (fVar2 <= *(float *)(param_1 + 0x144)) {
    FUN_8004a198(param_1,4);
  }
  return;
}



// ================= FUN_8004a0c4 @ 8004a0c4 =================

void FUN_8004a0c4(undefined4 param_1,int param_2)

{
  undefined4 uVar1;
  
  if (0.0 < *(float *)(param_2 + 0x1a4)) {
    return;
  }
  uVar1 = FUN_80040d90(0x42f00000,0x43340000);
                    /* WARNING: Subroutine does not return */
  *(undefined4 *)(param_2 + 0x1a4) = uVar1;
  FUN_800137f0();
}



// ================= FUN_8004a198 @ 8004a198 =================

void FUN_8004a198(void)

{
  return;
}



// ================= FUN_8004a1a4 @ 8004a1a4 =================

void FUN_8004a1a4(undefined4 param_1,int param_2)

{
  undefined4 uVar1;
  
  FUN_8004afc4();
  uVar1 = FUN_80043b60(s_the_catacombs_800bd0f8);
  FUN_8004a198(param_1,uVar1);
  *(undefined4 *)(param_2 + 0x24) = 0xffffffff;
  return;
}



// ================= FUN_8004a1b8 @ 8004a1b8 =================

void FUN_8004a1b8(void)

{
  undefined4 uVar1;
  undefined4 in_stack_00000018;
  int in_stack_0000001c;
  
  uVar1 = FUN_80043b60(s_the_catacombs_800bd0f8);
  FUN_8004a198(in_stack_00000018,uVar1);
  *(undefined4 *)(in_stack_0000001c + 0x24) = 0xffffffff;
  return;
}



// ================= FUN_8004a1ec @ 8004a1ec =================

void FUN_8004a1ec(int param_1)

{
  int iVar1;
  float fVar2;
  
  iVar1 = *(int *)(param_1 + 0x140) + -5;
  fVar2 = (float)iVar1;
  if (iVar1 < 0) {
    fVar2 = fVar2 + 4.2949673e+09;
  }
  if (fVar2 <= *(float *)(param_1 + 0x144)) {
    FUN_8004a198(param_1,4);
  }
  return;
}



// ================= FUN_8004a248 @ 8004a248 =================

void FUN_8004a248(undefined4 param_1,int param_2)

{
  undefined4 uVar1;
  
  FUN_8004afc4();
  uVar1 = FUN_80043b60(s_access_to_level_5_800bd0e4 + 8);
  FUN_8004a198(param_1,uVar1);
  *(undefined4 *)(param_2 + 0x24) = 0xffffffff;
  return;
}



// ================= FUN_8004a290 @ 8004a290 =================

void FUN_8004a290(int param_1,int param_2)

{
  int iVar1;
  int iVar2;
  float fVar3;
  
  iVar1 = *(int *)(param_2 + 0x20);
  if (iVar1 == 0x16) {
    iVar2 = *(int *)(param_2 + 0x188);
  }
  else {
    if ((iVar1 != 0x17) && (iVar1 != 0x18)) goto LAB_8004a2d8;
    iVar2 = *(int *)(param_2 + 0x188);
  }
  if (*(int *)(param_2 + 0x3c) < *(int *)(iVar2 + 0x1c) + -1) {
    return;
  }
LAB_8004a2d8:
  if ((iVar1 == 0x16) || (iVar1 == 0x18)) {
    iVar1 = *(int *)(param_1 + 0x140) + -2;
    fVar3 = (float)iVar1;
    if (iVar1 < 0) {
      fVar3 = fVar3 + 4.2949673e+09;
    }
    if (fVar3 <= *(float *)(param_1 + 0x144)) {
      FUN_8004a198(param_1,9);
    }
  }
  else {
    iVar1 = *(int *)(param_1 + 0x140) + -5;
    fVar3 = (float)iVar1;
    if (iVar1 < 0) {
      fVar3 = fVar3 + 4.2949673e+09;
    }
    if (fVar3 <= *(float *)(param_1 + 0x144)) {
      FUN_8004a198(param_1,9);
    }
  }
  return;
}



// ================= FUN_8004a330 @ 8004a330 =================

void FUN_8004a330(int param_1)

{
  int iVar1;
  float fVar2;
  
  iVar1 = *(int *)(param_1 + 0x140) + -5;
  fVar2 = (float)iVar1;
  if (iVar1 < 0) {
    fVar2 = fVar2 + 4.2949673e+09;
  }
  if (fVar2 <= *(float *)(param_1 + 0x144)) {
    FUN_8004a198(param_1,9);
  }
  return;
}



// ================= FUN_8004a380 @ 8004a380 =================

void FUN_8004a380(undefined4 param_1,int param_2)

{
  undefined4 uVar1;
  
  FUN_8004afc4();
  uVar1 = FUN_80043b60(s_the_ruins_800bd0d8 + 4);
  FUN_8004a198(param_1,uVar1);
  *(undefined4 *)(param_2 + 0x24) = 0xffffffff;
  return;
}



// ================= FUN_8004a3c8 @ 8004a3c8 =================

void FUN_8004a3c8(int param_1,int param_2)

{
  int iVar1;
  int iVar2;
  float fVar3;
  
  iVar1 = *(int *)(param_2 + 0x20);
  if (iVar1 == 0x16) {
    iVar2 = *(int *)(param_2 + 0x188);
  }
  else {
    if ((iVar1 != 0x17) && (iVar1 != 0x18)) goto LAB_8004a40c;
    iVar2 = *(int *)(param_2 + 0x188);
  }
  if (*(int *)(param_2 + 0x3c) < *(int *)(iVar2 + 0x1c)) {
    return;
  }
LAB_8004a40c:
  if ((iVar1 == 0x16) || (iVar1 == 0x18)) {
    iVar1 = *(int *)(param_1 + 0x140) + -2;
    fVar3 = (float)iVar1;
    if (iVar1 < 0) {
      fVar3 = fVar3 + 4.2949673e+09;
    }
    if (fVar3 <= *(float *)(param_1 + 0x144)) {
      FUN_8004a198(param_1,0xd);
    }
  }
  else {
    iVar1 = *(int *)(param_1 + 0x140) + -5;
    fVar3 = (float)iVar1;
    if (iVar1 < 0) {
      fVar3 = fVar3 + 4.2949673e+09;
    }
    if (fVar3 <= *(float *)(param_1 + 0x144)) {
      FUN_8004a198(param_1,0xd);
    }
  }
  return;
}



// ================= FUN_8004a4b4 @ 8004a4b4 =================

void FUN_8004a4b4(int param_1,int param_2)

{
  int iVar1;
  
  *(undefined4 *)(param_2 + 0x20) = 8;
  iVar1 = FUN_80039be8(0x80112cb8);
  if (iVar1 != 0) {
    FUN_80063b88(param_1,*(undefined4 *)(param_1 + 4),*(undefined4 *)(param_1 + 8),
                 *(undefined4 *)(param_1 + 0xc),0x43b10000);
    return;
  }
                    /* WARNING: Subroutine does not return */
  FUN_800137f0();
}



// ================= FUN_8004a5c4 @ 8004a5c4 =================

void FUN_8004a5c4(int param_1)

{
  int iVar1;
  float fVar2;
  
  iVar1 = *(int *)(param_1 + 0x140) + -5;
  fVar2 = (float)iVar1;
  if (iVar1 < 0) {
    fVar2 = fVar2 + 4.2949673e+09;
  }
  if (fVar2 <= *(float *)(param_1 + 0x144)) {
    FUN_8004a198(param_1,4);
  }
  return;
}



// ================= FUN_8004a620 @ 8004a620 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_8004a620(void)

{
  int iVar1;
  undefined4 local_14;
  undefined4 local_10;
  undefined4 local_c;
  undefined4 local_8;
  
  if ((_DAT_80112c74 & 0x20) != 0) {
    local_14 = DAT_800f2ce0;
    local_10 = 0;
    local_c = DAT_800f2ce4;
    local_8 = FUN_8002e2d0(0x800fa468,&local_14);
    FUN_80021ad0(local_8);
    iVar1 = FUN_8002e488(0x800fa468,local_8);
    if (iVar1 != 0) {
      *(undefined1 *)(iVar1 + 0x42) = 3;
    }
  }
  return;
}



// ================= FUN_8004a6a8 @ 8004a6a8 =================

void FUN_8004a6a8(int param_1)

{
  undefined4 uVar1;
  int iVar2;
  undefined4 *puVar3;
  
  iVar2 = 0xb;
  puVar3 = (undefined4 *)(param_1 + 4);
  uVar1 = *puVar3;
  while( true ) {
    FUN_80070e48(param_1,param_1,0xe7,0xffffffff,uVar1,*(undefined4 *)(param_1 + 8),
                 *(undefined4 *)(param_1 + 0xc),(float)iVar2);
    iVar2 = iVar2 + 1;
    if (iVar2 == 0xf) break;
    uVar1 = *puVar3;
  }
  FUN_80070e48(param_1,param_1,0xe7,0xffffffff,*puVar3,*(undefined4 *)(param_1 + 8),
               *(undefined4 *)(param_1 + 0xc),0x42c80000);
  return;
}



// ================= FUN_8004a748 @ 8004a748 =================

void FUN_8004a748(void)

{
  FUN_80070e48();
  return;
}



// ================= FUN_8004a76c @ 8004a76c =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_8004a76c(int param_1,int param_2)

{
  uint uVar1;
  int iVar2;
  uint uVar3;
  float *pfVar4;
  undefined4 local_4c;
  undefined4 local_48;
  undefined4 local_44;
  undefined1 auStack_40 [36];
  float fStack_1c;
  float fStack_14;
  
  pfVar4 = (float *)(param_1 + 4);
  FUN_80063b88(param_1,*pfVar4,*(undefined4 *)(param_1 + 8),*(undefined4 *)(param_1 + 0xc),
               DAT_800f2ce8);
  *(undefined4 *)(param_2 + 0x20) = 0x19;
  FUN_8004b520(param_1);
  FUN_80070e48(param_1,param_1,0xe7,*(undefined4 *)(*(int *)(param_1 + 0x18) + 0x34),*pfVar4,
               *(undefined4 *)(param_1 + 8),*(undefined4 *)(param_1 + 0xc),0x43160000);
  uVar3 = _DAT_80112c74 | 0x20;
  _DAT_80111a88 = 0;
  uVar1 = _DAT_80112c74 & 2;
  _DAT_80112c74 = uVar3;
  _DAT_80112df0 = param_1;
  if (uVar1 == 0) {
    local_4c = 0;
    local_48 = 0;
    local_44 = 0;
    FUN_80098b40(auStack_40,pfVar4,&local_4c);
    FUN_80098bc0(auStack_40);
    iVar2 = FUN_80063cec(param_1,(float)((double)*pfVar4 + DAT_800f2cf0 * (double)fStack_1c),
                         *(undefined4 *)(param_1 + 8),
                         (float)((double)*(float *)(param_1 + 0xc) +
                                DAT_800f2cf0 * (double)fStack_14),0x19f,0);
    if (iVar2 != 0) {
      *(undefined4 *)(iVar2 + 0x20) = DAT_800f2cf8;
    }
    _DAT_80112c74 = _DAT_80112c74 | 2;
  }
  FUN_8003988c(0x80112cb8,0x400);
  *(undefined4 *)(param_2 + 0x3c) = 0;
  return;
}



// ================= FUN_8004a868 @ 8004a868 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_8004a868(void)

{
  int iVar1;
  undefined4 unaff_s0;
  float *unaff_s1;
  undefined4 uStack00000010;
  undefined4 uStack00000014;
  float fStack00000038;
  float fStack0000003c;
  float fStack00000040;
  float in_stack_00000074;
  float in_stack_0000007c;
  int in_stack_00000094;
  
  fStack0000003c = unaff_s1[1];
  fStack00000038 = (float)((double)*unaff_s1 + DAT_800f2cf0 * (double)in_stack_00000074);
  fStack00000040 = (float)((double)unaff_s1[2] + DAT_800f2cf0 * (double)in_stack_0000007c);
  uStack00000010 = 0x19f;
  uStack00000014 = 0;
  iVar1 = FUN_80063cec(unaff_s0,fStack00000038);
  if (iVar1 != 0) {
    *(undefined4 *)(iVar1 + 0x20) = DAT_800f2cf8;
  }
  _DAT_80112c74 = _DAT_80112c74 | 2;
  FUN_8003988c(0x80112cb8,0x400);
  *(undefined4 *)(in_stack_00000094 + 0x3c) = 0;
  return;
}



// ================= FUN_8004a958 @ 8004a958 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_8004a958(int param_1,int param_2)

{
  if (*(int *)(param_2 + 0x3c) != 0) {
    FUN_8004b5a8();
    _DAT_80112df0 = 0;
    *(undefined4 *)(param_2 + 0x168) = 0;
    *(uint *)(param_1 + 0x1d0) = *(uint *)(param_1 + 0x1d0) | 0x1000;
  }
  return;
}



// ================= FUN_8004a9d0 @ 8004a9d0 =================

int FUN_8004a9d0(int param_1)

{
  int iVar1;
  int iVar2;
  
  iVar2 = *(short *)(*(int *)(param_1 + 0x18) + 0x44) * 0x1dc;
  iVar1 = iVar2 + -0x7fed8450;
  FUN_8003f860(iVar1);
  *(undefined1 **)(iVar2 + -0x7fed82e8) = &LAB_8004be90;
  *(char **)(iVar2 + -0x7fed82e0) = s_access_to_level_6_800bd108 + 8;
  *(undefined **)(iVar2 + -0x7fed82c8) = &DAT_800bd1ec;
  *(undefined4 *)(iVar2 + -0x7fed8324) = 0;
  *(undefined4 *)(iVar2 + -0x7fed8320) = 0;
  *(undefined4 *)(iVar2 + -0x7fed831c) = 0;
  *(undefined4 *)(iVar2 + -0x7fed8318) = 0;
  *(undefined4 *)(iVar2 + -0x7fed8314) = 0;
  *(undefined4 *)(iVar2 + -0x7fed82b8) = 0;
  *(undefined4 *)(iVar2 + -0x7fed82b4) = 0;
  FUN_8004bae8(param_1,iVar1);
  *(undefined4 *)(param_1 + 0x208) = 1;
  *(undefined4 *)(iVar2 + -0x7fed8430) = 0;
  *(undefined4 *)(iVar2 + -0x7fed8408) = 1;
  *(undefined4 *)(iVar2 + -0x7fed82dc) = 0x8004baf8;
  *(undefined4 *)(iVar2 + -0x7fed82d8) = 0x8004bb28;
  *(code **)(iVar2 + -0x7fed82d4) = FUN_8004d0fc;
  *(undefined2 *)(iVar2 + -0x7fed82c0) = 1;
  *(undefined2 *)(iVar2 + -0x7fed82be) = 0;
  *(undefined4 *)(iVar2 + -0x7fed8380) = 0;
  *(undefined4 *)(iVar2 + -0x7fed8384) = 0x3f800000;
  *(undefined4 *)(param_1 + 0x180) = 0x8004c0a0;
  *(undefined4 *)(iVar2 + -0x7fed82bc) = 0;
  FUN_8004ba50(iVar2 + -0x7fed8400);
  *(undefined2 *)(param_1 + 0x1dc) = 0x2ee;
  *(undefined4 *)(iVar2 + -0x7fed82ac) = 0xffffffff;
  *(undefined4 *)(iVar2 + -0x7fed82a8) = 0xffffffff;
  *(undefined4 *)(iVar2 + -0x7fed82b0) = 0;
  FUN_8004c644(iVar2 + -0x7fed82a4,*(int *)(iVar2 + -0x7fed82c8) + 0x18,param_1,0x8004ca30,
               &DAT_8004c9c0);
  FUN_8004c644(iVar2 + -0x7fed828c,*(int *)(iVar2 + -0x7fed82c8) + 0xc,param_1,&DAT_8004c918,
               0x8004c8bc);
  return iVar1;
}



// ================= FUN_8004ac4c @ 8004ac4c =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_8004ac4c(int param_1,int param_2)

{
  float fVar1;
  
  if ((((*(int *)(param_2 + 0x34) << 6 < 0) && (*(float *)(param_2 + 0x1a0) == 0.0)) &&
      (*(float *)(param_2 + 0x140) < 1536.0)) &&
     ((fVar1 = (float)FUN_80040d30((float)((double)*(float *)(_DAT_801020bc + 100) + DAT_800f2d18),
                                   *(undefined4 *)(param_1 + 100)), (double)fVar1 < DAT_800f2d20 &&
      (((0.0 < *(float *)(param_2 + 0x158) && (*(float *)(param_2 + 0x154) < 0.0)) ||
       ((*(float *)(param_2 + 0x158) < 0.0 && (0.0 < *(float *)(param_2 + 0x154))))))))) {
    *(undefined4 *)(param_2 + 0x1a0) = 0x41700000;
    FUN_80003ec8(0x800f9fb0,0xff,0x40,0xff,0xff,0xff);
  }
  *(float *)(param_2 + 0x1a0) = *(float *)(param_2 + 0x1a0) - DAT_800b6ba0;
  if (*(float *)(param_2 + 0x1a0) < 0.0) {
    *(undefined4 *)(param_2 + 0x1a0) = 0;
  }
  return;
}



// ================= FUN_8004adac @ 8004adac =================

void FUN_8004adac(int param_1,int param_2)

{
  undefined4 uVar1;
  float fVar2;
  float fVar3;
  double dVar4;
  
  uVar1 = FUN_80013a74(param_2 + 0xf0);
  fVar2 = (float)FUN_80040d30(uVar1,*(undefined4 *)(param_1 + 100));
  if (*(short *)(param_1 + 0x1dc) == 0) {
    fVar2 = *(float *)(param_2 + 300);
    *(float *)(param_2 + 0x198) = *(float *)(param_2 + 0x198) - fVar2 / 8192.0;
    *(float *)(param_2 + 300) = fVar2 - fVar2 / 512.0;
  }
  else {
    if ((double)fVar2 < DAT_800f2d28) {
      dVar4 = -((double)(*(float *)(param_2 + 0xd8) * 4.0) * DAT_800f2d30);
    }
    else {
      dVar4 = (double)(*(float *)(param_2 + 0xd8) * 4.0) * DAT_800f2d38;
    }
    *(float *)(param_2 + 0x198) =
         *(float *)(param_2 + 0x198) + ((float)dVar4 - *(float *)(param_2 + 0x198)) / 2.0;
  }
  fVar2 = *(float *)(param_2 + 0x198);
  *(float *)(param_2 + 300) = *(float *)(param_2 + 300) + fVar2;
  *(float *)(param_2 + 0x130) = *(float *)(param_2 + 0x130) + fVar2;
  *(float *)(param_2 + 0x134) = *(float *)(param_2 + 0x134) + fVar2;
  *(float *)(param_2 + 0x138) = *(float *)(param_2 + 0x138) + fVar2;
  if (*(int *)(param_2 + 0x20) == 3) {
    *(float *)(param_2 + 0x19c) = -*(float *)(param_2 + 0x114);
    if (DAT_800f2d40 < (double)-*(float *)(param_2 + 0x114)) {
      *(undefined4 *)(param_2 + 0x19c) = DAT_800f2d48;
      fVar2 = *(float *)(param_2 + 0x19c);
    }
    else {
      fVar2 = *(float *)(param_2 + 0x19c);
      if (DAT_800f2d50 <= (double)fVar2) {
        fVar3 = *(float *)(param_2 + 0x13c);
        goto LAB_8004af68;
      }
      *(undefined4 *)(param_2 + 0x19c) = DAT_800f2d58;
      fVar2 = *(float *)(param_2 + 0x19c);
    }
  }
  else {
    *(undefined4 *)(param_2 + 0x19c) = 0;
    fVar2 = *(float *)(param_2 + 0x19c);
  }
  fVar3 = *(float *)(param_2 + 0x13c);
LAB_8004af68:
  *(float *)(param_2 + 0x13c) = fVar3 + (fVar2 - fVar3) / 8.0;
  return;
}



// ================= FUN_8004af90 @ 8004af90 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_8004af90(int param_1,int param_2)

{
  int *piVar1;
  code *pcVar2;
  int iVar3;
  short sVar4;
  
  FUN_8004bb4c();
  FUN_8004bcac(param_1,param_2);
  FUN_8004d0fc(param_1,param_2);
  if (*(short *)(param_1 + 0x1dc) < 1) {
    iVar3 = *(int *)(param_1 + 0x130);
  }
  else {
    FUN_8004c51c(param_1,param_2);
    iVar3 = *(int *)(param_1 + 0x130);
  }
  if (iVar3 << 0xe < 0) {
    return;
  }
  *(float *)(param_2 + 0x194) = *(float *)(param_2 + 0x194) - DAT_800b6ba0;
  if (*(float *)(param_2 + 0x194) < 0.0) {
    *(undefined4 *)(param_2 + 0x194) = 0;
    sVar4 = *(short *)(param_1 + 0x1dc);
  }
  else {
    sVar4 = *(short *)(param_1 + 0x1dc);
  }
  if (sVar4 < 1) {
    if (*(int *)(param_2 + 0x20) == 10) {
      iVar3 = *(int *)(param_2 + 0x188);
    }
    else {
      *(undefined4 *)(param_2 + 300) = 0;
      *(undefined4 *)(param_2 + 0x198) = DAT_800f2d5c;
      FUN_8004c080(param_1,10);
      if (*(short *)(*(int *)(param_1 + 0x18) + 0x44) == 0) {
        _DAT_80112c74 = _DAT_80112c74 | 0x104;
      }
      else {
        _DAT_80112c74 = _DAT_80112c74 | 0x208;
      }
      _DAT_80112c98 = 0;
      iVar3 = *(int *)(param_2 + 0x188);
    }
  }
  else {
    iVar3 = *(int *)(param_2 + 0x188);
  }
  FUN_8004c670(param_2 + 0x1ac,iVar3 + 0x18);
  FUN_8004c670(param_2 + 0x1c4,*(int *)(param_2 + 0x188) + 0xc);
  FUN_8004c1d8(param_1,param_2);
  if (-1 < *(int *)(param_2 + 0x20)) {
    pcVar2 = *(code **)(*(int *)(param_2 + 0x170) + *(int *)(param_2 + 0x20) * 0x14 + 4);
    if (pcVar2 == (code *)0x0) {
      piVar1 = *(int **)(param_2 + 0x188);
      goto LAB_8004b120;
    }
    (*pcVar2)(param_1,param_2);
  }
  piVar1 = *(int **)(param_2 + 0x188);
LAB_8004b120:
  if (*(int *)(param_2 + 0x18) < *piVar1) {
    *(int **)(param_2 + 0x188) = piVar1 + 9;
    FUN_8004bae8(param_1,param_2);
    iVar3 = *(int *)(param_2 + 0x20);
  }
  else {
    iVar3 = *(int *)(param_2 + 0x20);
  }
  if ((iVar3 != 0) && (iVar3 != 1)) {
    *(undefined4 *)(param_2 + 0xcc) = *(undefined4 *)(*(int *)(param_2 + 0x188) + 4);
  }
  return;
}



// ================= FUN_8004b148 @ 8004b148 =================

void FUN_8004b148(void)

{
  int unaff_s0;
  
  if ((*(int *)(unaff_s0 + 0x20) != 0) && (*(int *)(unaff_s0 + 0x20) != 1)) {
    *(undefined4 *)(unaff_s0 + 0xcc) = *(undefined4 *)(*(int *)(unaff_s0 + 0x188) + 4);
  }
  return;
}



// ================= FUN_8004b180 @ 8004b180 =================

void FUN_8004b180(void)

{
  FUN_8003fb48();
  return;
}



// ================= FUN_8004b1a0 @ 8004b1a0 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_8004b1a0(int param_1,int param_2)

{
  int iVar1;
  int iVar2;
  int iVar3;
  
  iVar1 = _DAT_801020bc;
  iVar3 = *(int *)(param_1 + 0x17c);
  if ((((_DAT_801020bc == *(int *)(param_2 + 0x24)) && (0 < *(short *)(_DAT_801020bc + 0x1dc))) &&
      (iVar2 = *(int *)(iVar3 + 0x20), iVar2 != 8)) &&
     (((iVar2 != 9 && (iVar2 != 10)) &&
      ((DAT_800f2d60 < (double)*(float *)(iVar3 + 0xd8) && (*(float *)(iVar3 + 0x194) == 0.0)))))) {
    FUN_8005ef70(param_1,0x1d2,0x3f800000,0);
                    /* WARNING: Subroutine does not return */
    FUN_800710f8(iVar1,10,1,1);
  }
  return;
}



// ================= FUN_8004b280 @ 8004b280 =================

void FUN_8004b280(void)

{
  undefined4 uStack00000014;
  
  uStack00000014 = 0x42c80000;
  FUN_80061840();
  FUN_8003773c(0x80112e30,0x40a00000);
  FUN_8003773c(0x80112e40,0x40a00000);
  FUN_8003773c(0x80112e50,0x40a00000);
  return;
}



// ================= FUN_8004b2d8 @ 8004b2d8 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_8004b2d8(int param_1,int param_2)

{
  bool bVar1;
  int iVar2;
  double dVar3;
  float local_10;
  undefined4 local_c;
  float local_8;
  float fVar4;
  
  fVar4 = *(float *)(param_1 + 4);
  dVar3 = (double)(ulonglong)(uint)fVar4;
  *(float *)(param_2 + 0x18c) =
       fVar4 * fVar4 + *(float *)(param_1 + 0xc) * *(float *)(param_1 + 0xc);
  if (*(float *)(param_2 + 0x18c) != 0.0) {
                    /* WARNING: Subroutine does not return */
    FUN_8009e840();
  }
  *(undefined4 *)(param_2 + 0x18c) = 0;
  FUN_80040d90(DAT_800f2d68,DAT_800f2d6c);
  bVar1 = false;
  if (*(float *)(param_2 + 0x124) < SUB84(dVar3,0)) {
    *(short *)(param_2 + 400) = *(short *)(param_2 + 400) + 1;
    if (1 < *(short *)(param_2 + 400)) {
      *(undefined2 *)(param_2 + 400) = 0;
    }
    bVar1 = true;
  }
  iVar2 = _DAT_801020bc;
  local_10 = *(float *)(_DAT_801020bc + 4);
  local_8 = *(float *)(_DAT_801020bc + 0xc);
  local_c = 0;
  FUN_80013b7c();
  if (*(short *)(param_2 + 400) == 0) {
    if (bVar1) {
      fVar4 = local_10 * local_10 + local_8 * local_8;
      if (fVar4 != 0.0) {
                    /* WARNING: Subroutine does not return */
        FUN_8009e840();
      }
      if (DAT_800f2d70 < (double)fVar4) {
        local_10 = (float)((double)local_10 * DAT_800f2d78);
        local_8 = (float)((double)local_8 * DAT_800f2d78);
        dVar3 = DAT_800f2d78;
      }
      else {
        local_10 = (float)((double)local_10 * DAT_800f2d80);
        local_8 = (float)((double)local_8 * DAT_800f2d80);
        dVar3 = DAT_800f2d80;
      }
    }
    else {
      local_10 = *(float *)(param_2 + 0x118);
      local_c = *(undefined4 *)(param_2 + 0x11c);
      local_8 = *(float *)(param_2 + 0x120);
    }
  }
  else if (*(short *)(param_2 + 400) == 1) {
                    /* WARNING: Subroutine does not return */
    FUN_8009e850();
  }
  fVar4 = SUB84(dVar3,0);
  *(float *)(param_2 + 0x118) = local_10;
  *(undefined4 *)(param_2 + 0x11c) = local_c;
  *(float *)(param_2 + 0x120) = local_8;
  FUN_8005f3ec(param_1,local_10);
  *(float *)(param_2 + 0x128) = fVar4;
  if (fVar4 != 0.0) {
                    /* WARNING: Subroutine does not return */
    FUN_8009e840(*(undefined4 *)(param_2 + 0x128));
  }
  *(undefined4 *)(param_2 + 0x124) = 0;
  FUN_80074860(param_1,*(float *)(param_2 + 0x118),*(undefined4 *)(param_2 + 0x11c),
               *(undefined4 *)(param_2 + 0x120),iVar2,0x3fc00000);
  *(float *)(param_2 + 0x114) = fVar4;
  return;
}



// ================= FUN_8004b520 @ 8004b520 =================

void FUN_8004b520(void)

{
  int unaff_s0;
  float in_f0;
  float fVar1;
  undefined4 uVar2;
  uint in_f19;
  undefined4 *puStack00000030;
  float in_stack_0000004c;
  undefined4 in_stack_00000050;
  undefined4 in_stack_00000054;
  float fStack00000058;
  undefined4 in_stack_00000060;
  
  puStack00000030 = (undefined4 *)(unaff_s0 + 0x118);
  fStack00000058 =
       (float)((double)in_stack_0000004c - (double)in_f0 * (double)((ulonglong)in_f19 << 0x20));
  *puStack00000030 = in_stack_00000050;
  *(undefined4 *)(unaff_s0 + 0x11c) = in_stack_00000054;
  *(float *)(unaff_s0 + 0x120) = fStack00000058;
  fVar1 = (float)FUN_8005f3ec(in_stack_00000060,in_stack_00000050);
  *(float *)(unaff_s0 + 0x128) = fVar1;
  if (fVar1 == 0.0) {
    *(undefined4 *)(unaff_s0 + 0x124) = 0;
    uVar2 = FUN_80074860(in_stack_00000060,*puStack00000030,puStack00000030[1],puStack00000030[2]);
    *(undefined4 *)(unaff_s0 + 0x114) = uVar2;
    return;
  }
                    /* WARNING: Subroutine does not return */
  FUN_8009e840(*(undefined4 *)(unaff_s0 + 0x128));
}



// ================= FUN_8004b5a8 @ 8004b5a8 =================

void FUN_8004b5a8(void)

{
                    /* WARNING: Subroutine does not return */
  FUN_8009e840();
}



// ================= FUN_8004b61c @ 8004b61c =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

undefined4 FUN_8004b61c(int param_1,int param_2)

{
  undefined4 uVar1;
  int iVar2;
  
  if ((*(uint *)(param_1 + 0x1d0) & 0x800) == 0) {
    uVar1 = 0;
  }
  else {
    *(uint *)(param_1 + 0x1d0) = *(uint *)(param_1 + 0x1d0) & 0xfffff7ff;
    *(short *)(param_2 + 0x192) = *(short *)(param_2 + 0x192) + 1;
    if (*(short *)(param_2 + 0x192) < *(short *)(*(int *)(param_2 + 0x188) + 8)) {
      uVar1 = 0;
    }
    else {
      *(undefined2 *)(param_2 + 0x192) = 0;
      if (*(int *)(param_2 + 0x20) == 10) {
        uVar1 = 0;
      }
      else {
        *(undefined4 *)(param_2 + 0x24) = 0xffffffff;
        if (*(short *)(&DAT_800bd2a0 +
                      ((int)(((double)(*(float *)(_DAT_801020bc + 100) - *(float *)(param_1 + 100))
                             - DAT_800f2d88) / DAT_800f2d90) & 3U) * 2) == 0) {
                    /* WARNING: Subroutine does not return */
          FUN_800137f0(param_1);
        }
        FUN_8004c080(param_1,(int)*(short *)(&DAT_800bd2a0 +
                                            ((int)(((double)(*(float *)(_DAT_801020bc + 100) -
                                                            *(float *)(param_1 + 100)) -
                                                   DAT_800f2d88) / DAT_800f2d90) & 3U) * 2));
        iVar2 = FUN_8001ba74(param_1);
        if (iVar2 != 0) {
          *(undefined4 *)(param_1 + 0x20) = DAT_800f2d98;
        }
        uVar1 = 1;
      }
    }
  }
  return uVar1;
}



// ================= FUN_8004b770 @ 8004b770 =================

void FUN_8004b770(int *param_1,int *param_2)

{
  int iVar1;
  
  param_1[5] = (int)((float)param_1[5] - DAT_800b6ba0);
  if ((float)param_1[5] < 0.0) {
    iVar1 = *param_2;
    param_1[4] = 0;
    param_1[3] = iVar1;
    param_1[5] = param_2[2];
    iVar1 = param_1[3];
  }
  else {
    iVar1 = param_1[3];
  }
  if (((iVar1 != 0) &&
      (iVar1 = (*(code *)param_1[1])(*param_1,*(undefined4 *)(*param_1 + 0x17c)), iVar1 != 0)) &&
     (param_1[4] = (int)((float)param_1[4] - DAT_800b6ba0), (float)param_1[4] <= 0.0)) {
    iVar1 = param_2[1];
    param_1[3] = param_1[3] + -1;
    param_1[4] = iVar1;
    (*(code *)param_1[2])(*param_1,*(undefined4 *)(*param_1 + 0x17c));
  }
  return;
}



// ================= FUN_8004b854 @ 8004b854 =================

void FUN_8004b854(int param_1)

{
                    /* WARNING: Subroutine does not return */
  FUN_8009e850(*(float *)(param_1 + 100) / 2.0);
}



// ================= FUN_8004b8a8 @ 8004b8a8 =================

void FUN_8004b8a8(undefined8 param_1,undefined4 param_2)

{
  int unaff_s0;
  float in_f2;
  float in_f4;
  float in_f10;
  undefined4 uStack00000048;
  float fStack0000004c;
  undefined4 uStack00000050;
  
  fStack0000004c = in_f10 * in_f2;
                    /* WARNING: Subroutine does not return */
  uStack00000048 = param_2;
  uStack00000050 = param_2;
  FUN_8009e6d0(*(float *)(unaff_s0 + 100) / in_f4);
}



// ================= FUN_8004b950 @ 8004b950 =================

void FUN_8004b950(undefined4 param_1,undefined4 param_2,undefined4 param_3,undefined4 param_4)

{
  undefined4 local_c;
  undefined4 local_8;
  undefined4 local_4;
  
  FUN_8004c754(param_1,param_4,&local_c);
  FUN_80070e48(param_1,param_1,param_3,0xffffffff,local_c,local_8,local_4,0x3f800000);
  return;
}



// ================= FUN_8004b9bc @ 8004b9bc =================

void FUN_8004b9bc(undefined4 param_1,undefined4 param_2)

{
  FUN_8004c850(param_1,param_2,0x11b,&DAT_800bd2a8);
  FUN_8004c850(param_1,param_2,0x118,&DAT_800bd2b4);
  FUN_8005ef70(param_1,0x1b,0x3f800000,0);
  return;
}



// ================= FUN_8004ba50 @ 8004ba50 =================

undefined1 FUN_8004ba50(undefined4 param_1,int param_2)

{
  uint in_at;
  undefined1 uVar1;
  double in_f0_1;
  
  if ((double)((ulonglong)in_at << 0x20) <= in_f0_1) {
    uVar1 = 0;
    if (((*(uint *)(param_2 + 0x34) & 0x100000) != 0) &&
       (uVar1 = 0, (double)*(float *)(param_2 + 0x15c) < DAT_800f2da0)) {
      uVar1 = 1;
    }
  }
  else {
    uVar1 = 0;
  }
  return uVar1;
}



// ================= FUN_8004bac0 @ 8004bac0 =================

void FUN_8004bac0(undefined4 param_1,undefined4 param_2)

{
  FUN_8004c850(param_1,param_2,0x11f,&DAT_800bd2c0);
  FUN_8004c850(param_1,param_2,0x11f,&DAT_800bd2cc);
  if ((DAT_800b6b98 & 3) == 3) {
    FUN_8005ef70(param_1,0x11,0x3f800000,0);
  }
  return;
}



// ================= FUN_8004bae8 @ 8004bae8 =================

void FUN_8004bae8(void)

{
  undefined4 in_stack_00000018;
  undefined4 in_stack_0000001c;
  
  FUN_8004c850(in_stack_00000018,in_stack_0000001c,0x11f);
  if ((DAT_800b6b98 & 3) == 3) {
    FUN_8005ef70(in_stack_00000018,0x11,0x3f800000,0);
  }
  return;
}



// ================= FUN_8004bb4c @ 8004bb4c =================

undefined1 FUN_8004bb4c(undefined4 param_1,int param_2)

{
  uint in_at;
  undefined1 uVar1;
  double in_f0_1;
  double in_f6_7;
  
  if (in_f0_1 <= in_f6_7) {
    if ((double)((ulonglong)in_at << 0x20) <= in_f0_1) {
      uVar1 = 0;
      if (((*(uint *)(param_2 + 0x34) & 0x100000) != 0) &&
         (uVar1 = 0, (double)*(float *)(param_2 + 0x15c) < DAT_800f2da8)) {
        uVar1 = 1;
      }
    }
    else {
      uVar1 = 0;
    }
  }
  else {
    uVar1 = 0;
  }
  return uVar1;
}



// ================= FUN_8004bbd8 @ 8004bbd8 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_8004bbd8(int param_1,int param_2)

{
  short sVar1;
  
  *(uint *)(param_1 + 0x130) = *(uint *)(param_1 + 0x130) | 0x200000;
  *(undefined4 *)(param_2 + 0xcc) = 0;
  sVar1 = *(short *)(*(int *)(param_1 + 0x18) + 0x44);
  if ((sVar1 == 0) && ((_DAT_80112c74 & 0x80) != 0)) {
    _DAT_80112c98 = _DAT_80112c98 + DAT_800b6ba0;
    if (7.5 < _DAT_80112c98) {
      FUN_8004c080(param_1,1);
    }
  }
  else if (((sVar1 == 1) && ((_DAT_80112c74 & 0x100) != 0)) &&
          (_DAT_80112c98 = _DAT_80112c98 + DAT_800b6ba0, 45.0 < _DAT_80112c98)) {
    FUN_8004c080(param_1,1);
  }
  return;
}



// ================= FUN_8004bcac @ 8004bcac =================

void FUN_8004bcac(undefined4 param_1)

{
  int in_at;
  int in_v0;
  
  *(float *)(in_v0 + 0x8ce8) = *(float *)(in_at + -0x7318) + DAT_800b6ba0;
  if (45.0 < *(float *)(in_v0 + 0x8ce8)) {
    FUN_8004c080(param_1,1);
  }
  return;
}



// ================= FUN_8004bd08 @ 8004bd08 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_8004bd08(int param_1)

{
  undefined1 auStack_10 [12];
  int local_4;
  
  local_4 = _DAT_801020bc;
                    /* WARNING: Subroutine does not return */
  FUN_80014518(auStack_10,param_1 + 4,_DAT_801020bc + 4);
}



// ================= FUN_8004bd74 @ 8004bd74 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_8004bd74(int param_1,int param_2)

{
  short sVar1;
  
  *(undefined4 *)(param_2 + 0x20) = 1;
  *(uint *)(param_1 + 0x130) = *(uint *)(param_1 + 0x130) & 0xffdfffff;
  FUN_8004ba50(param_2 + 0x50);
  sVar1 = *(short *)(*(int *)(param_1 + 0x18) + 0x44);
  if (sVar1 == 0) {
    _DAT_80112df0 = param_1;
    FUN_80038ee4(0x80112cb8,0xe);
  }
  else if (sVar1 == 1) {
    _DAT_80112df0 = param_1;
    FUN_8003988c(0x80112cb8,0x20);
  }
  return;
}



// ================= FUN_8004bebc @ 8004bebc =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_8004bebc(undefined4 param_1)

{
  if (_DAT_80128f74 != 0) {
    FUN_8004c080(param_1,3);
  }
  return;
}



// ================= FUN_8004beec @ 8004beec =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_8004beec(int param_1,int param_2)

{
  double dVar1;
  float fVar2;
  float local_c;
  
  fVar2 = *(float *)(param_2 + 0x114);
  dVar1 = (double)(*(float *)(param_2 + 0xd8) / 14.0);
  if (1.0 < dVar1) {
    dVar1 = 1.0;
  }
  local_c = (float)(dVar1 * DAT_800f2db8);
  *(undefined4 *)(param_2 + 0x20) = 3;
  if (_DAT_80128f74 == 0) {
    FUN_8004c080(param_1,2);
  }
  else if (*(int *)(param_2 + 0x20) != 6) {
    dVar1 = (double)fVar2;
    if (dVar1 < DAT_800f2dc0) {
                    /* WARNING: Subroutine does not return */
      FUN_800137f0();
    }
    if (dVar1 < DAT_800f2dc8) {
      local_c = local_c * 2.0;
      *(float *)(param_1 + 0x1c) = *(float *)(param_2 + 0xf0) * 2.0;
      *(float *)(param_1 + 0x24) = *(float *)(param_2 + 0xf8) * 2.0;
      FUN_8004d13c(param_1,*(undefined4 *)(param_1 + 4),*(undefined4 *)(param_1 + 8),
                   *(undefined4 *)(param_1 + 0xc),0x43eb0000);
    }
    else if (DAT_800f2dd0 < dVar1) {
      local_c = local_c * 2.0;
      *(float *)(param_1 + 0x1c) = *(float *)(param_2 + 0xf0) * 2.0;
      *(float *)(param_1 + 0x24) = *(float *)(param_2 + 0xf8) * 2.0;
      FUN_8004d13c(param_1,*(undefined4 *)(param_1 + 4),*(undefined4 *)(param_1 + 8),
                   *(undefined4 *)(param_1 + 0xc),0x43eb0000);
    }
  }
  FUN_800401ec(param_1,param_2,local_c,fVar2);
  return;
}



// ================= FUN_8004c080 @ 8004c080 =================

void FUN_8004c080(void)

{
  float in_at;
  int unaff_s0;
  int unaff_s1;
  float in_f2;
  uint in_fcsr;
  float in_stack_0000002c;
  undefined4 in_stack_00000034;
  
  if ((in_fcsr >> 0x17 & 1) != 0) {
    in_stack_0000002c = in_f2 * in_at;
    *(float *)(unaff_s1 + 0x1c) = *(float *)(unaff_s0 + 0xf0) * in_at;
    *(float *)(unaff_s1 + 0x24) = *(float *)(unaff_s0 + 0xf8) * in_at;
    FUN_8004d13c(unaff_s1,*(undefined4 *)(unaff_s1 + 4),*(undefined4 *)(unaff_s1 + 8),
                 *(undefined4 *)(unaff_s1 + 0xc));
  }
  FUN_800401ec(unaff_s1,unaff_s0,in_stack_0000002c,in_stack_00000034);
  return;
}



// ================= FUN_8004c108 @ 8004c108 =================

void FUN_8004c108(undefined4 param_1,int param_2)

{
  if (*(int *)(param_2 + 0x3c) != 0) {
    FUN_8004c080(param_1,3);
  }
  return;
}



// ================= FUN_8004c134 @ 8004c134 =================

void FUN_8004c134(undefined4 param_1,int param_2)

{
  if (*(int *)(param_2 + 0x3c) != 0) {
    FUN_8004c080(param_1,3);
  }
  return;
}



// ================= FUN_8004c160 @ 8004c160 =================

void FUN_8004c160(int param_1,int param_2)

{
  *(undefined4 *)(param_2 + 0x20) = 10;
  if (*(int *)(param_2 + 0x1a4) != -1) {
    *(undefined4 *)(param_2 + 0x1a4) = 0xffffffff;
    FUN_8008a664(*(undefined4 *)(param_2 + 0x1a8));
  }
  *(undefined4 *)(param_2 + 0x168) = 0;
  *(uint *)(param_1 + 0x1d0) = *(uint *)(param_1 + 0x1d0) | 0x1000;
  return;
}



// ================= FUN_8004c1bc @ 8004c1bc =================

void FUN_8004c1bc(undefined4 param_1,int param_2)

{
  if (*(int *)(param_2 + 0x1a8) != -1) {
    FUN_8008a664();
    *(undefined4 *)(param_2 + 0x1a8) = 0xffffffff;
  }
  return;
}



// ================= FUN_8004c1d8 @ 8004c1d8 =================

void FUN_8004c1d8(undefined4 param_1,int param_2)

{
  int iStack0000001c;
  
  iStack0000001c = param_2;
  FUN_8008a664();
  *(undefined4 *)(iStack0000001c + 0x1a8) = 0xffffffff;
  return;
}



// ================= FUN_8004c1fc @ 8004c1fc =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

void FUN_8004c1fc(undefined4 param_1,int param_2)

{
  if ((*(int *)(param_2 + 0x20) == 10) || (_DAT_8011983c != 0)) {
    FUN_8004d0bc();
  }
  return;
}



// ================= FUN_8004c23c @ 8004c23c =================

void FUN_8004c23c(int param_1)

{
  undefined4 uVar1;
  int iVar2;
  int iVar3;
  float in_stack_00000010;
  
  iVar2 = *(int *)(param_1 + 0x17c);
  if ((*(int *)(iVar2 + 0x20) != 0) && (*(int *)(iVar2 + 0x20) != 10)) {
    iVar3 = (int)in_stack_00000010;
    if ((iVar3 != 0x1d3) && (iVar3 != 0x1d4)) {
      if (iVar3 == 0x1d6) {
                    /* WARNING: Subroutine does not return */
        FUN_800137f0();
      }
      if (iVar3 != 0x1d7) {
        FUN_8005ef70(param_1,iVar3,0x3f800000,0);
        return;
      }
    }
    if (*(int *)(iVar2 + 0x1a8) == -1) {
      *(int *)(iVar2 + 0x1a4) = iVar3;
    }
    else {
      if (iVar3 == *(int *)(iVar2 + 0x1a4)) {
        return;
      }
      FUN_8004d0bc(param_1,iVar2);
      *(int *)(iVar2 + 0x1a4) = iVar3;
    }
    uVar1 = FUN_8005ef70(param_1,iVar3,0x3f800000,0);
    *(undefined4 *)(iVar2 + 0x1a8) = uVar1;
  }
  return;
}



// ================= FUN_8004c36c @ 8004c36c =================

void FUN_8004c36c(undefined4 param_1,int param_2)

{
  FUN_800430a8(param_2 + 0x188,param_1);
  return;
}



// ================= FUN_8004c398 @ 8004c398 =================

/* WARNING: Globals starting with '_' overlap smaller symbols at the same address */

undefined4 FUN_8004c398(int param_1)

{
  undefined4 uVar1;
  
  FUN_8003f860(0x80127f70);
  _DAT_8012815c = 0;
  _DAT_80112c88 = FUN_8002e2d0(0x800fa468,&DAT_800bdef8);
  _DAT_80112c8c = FUN_8002e2d0(0x800fa468,&DAT_800bdf04);
  _DAT_801280d4 = 0x8004d26c;
  _DAT_801280d8 = 0x8004d77c;
  _DAT_801280dc = 0x8004e068;
  uVar1 = 0;
  _DAT_801280e0 = &DAT_800bd430;
  _DAT_8012809c = 0;
  _DAT_801280a0 = 0;
  _DAT_801280f4 = &DAT_800bd8b8;
  FUN_8004d4c4(param_1,0x80127f70);
  _DAT_80127f90 = 2;
  _DAT_80127fb8 = 1;
  _DAT_8012803c = 0x3f800000;
  _DAT_801280e4 = 0x8004db74;
  _DAT_801280e8 = &DAT_8004dbb0;
  _DAT_80128040 = uVar1;
  FUN_8004d484(0x80127fc0);
  *(undefined2 *)(param_1 + 0x1dc) = 3000;
  _DAT_8012816c = 0;
  _DAT_801280d0 = 0x80128198;
  _DAT_8012817c = uVar1;
  _DAT_80128180 = uVar1;
  _DAT_80128188 = uVar1;
  _DAT_8012818c = uVar1;
  _DAT_80128190 = uVar1;
  _DAT_80128194 = uVar1;
  FUN_80040ec8(0x80128198,param_1,0x5dc,&DAT_800bd320,8);
  _DAT_801281bc = 0;
  _DAT_801281c0 = &DAT_800bd2e0;
  _DAT_801281c4 = 0x42f00000;
  _DAT_801281c8 = uVar1;
  _DAT_801281cc = 0;
  _DAT_801281d4 = &DAT_800bd9d8;
  _DAT_801281d0 = &DAT_800bd9d8;
  return 0x80127f70;
}



