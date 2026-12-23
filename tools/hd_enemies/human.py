"""The human model's part and texture choice per node: romstruc.c GetModelIndex and GetHumanTextureIndex, aistruc.c
CAIDynamic__RandomizeHuman. One place, so every tool dresses a human as the game does."""
ROOT, LUPLEG, LLOWLEG, LFOOT, LTOES, RUPLEG, RLOWLEG, RFOOT, RTOES, TORSO, LSHOULDER, LUPARM, LLOWARM, LHAND, \
    RSHOULDER, RUPARM, RLOWARM, RHAND, NECK, HEAD = range(20)
UPPER = {TORSO, ROOT, LSHOULDER, LUPARM, LLOWARM, LHAND, RSHOULDER, RUPARM, RLOWARM, RHAND}
ARMS = UPPER - {TORSO, ROOT}
LEGS = {LUPLEG, LLOWLEG, LFOOT, RUPLEG, RLOWLEG, RFOOT}
WEAPONS = {0: (1, 14, 2), 1: (1, 14, 2), 3: (3, 16)}         # random weapon model by attack style
SHINS, SHOULDERS = {1, 2, 4, 5, 7}, {3}


def model(style, base, weapon, extra):
    def of(node):
        if node == RHAND and style in WEAPONS:
            return weapon
        if node in (LLOWLEG, RLOWLEG) and style in SHINS or node in (LSHOULDER, RSHOULDER) and style in SHOULDERS:
            return extra
        return base
    return of


def texture(style, head=0, clock=0):
    def of(node):
        if style < 9:
            return head if node == HEAD else (1 if style in (2, 3, 6, 8) else 0) if node in UPPER else 0
        if style < 18:
            return head if node == HEAD else 5 if node in (TORSO, ROOT) else 0 if node in ARMS else 2 if node in LEGS else 0
        if style < 22:
            return 1 if node == NECK else 2 if node in UPPER else 0
        if style < 25:
            return 2 if node == NECK else 3 if node in UPPER else 1 if node in LEGS else 0
        if style < 27:
            if node == HEAD:
                return clock % 9 + (0 if style == 25 else 9)
            return (0 if style == 25 else 1) if node in UPPER | LEGS | {NECK} else 0
        if style < 28:
            return 4 if node in UPPER else 1 if node in LEGS else 3 if node == NECK else 0
        if style < 30:
            d = style - 28
            return 4 + d if node == NECK else 2 + d if node in LEGS else 6 + d if node in UPPER else 0
        return 0
    return of
