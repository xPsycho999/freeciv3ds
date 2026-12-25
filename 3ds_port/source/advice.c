#include "advice.h"

#include "fc_config.h"
#include "fc_types.h"

#include "city.h"
#include "effects.h"
#include "game.h"
#include "government.h"
#include "improvement.h"
#include "map.h"
#include "player.h"
#include "research.h"
#include "srv_main.h"
#include "tech.h"
#include "tile.h"
#include "unit.h"
#include "unittype.h"

#include "game_loop.h"

static bool is_military_unit(const struct unit *punit)
{
    return !unit_has_type_flag(punit, UTYF_CIVILIAN);
}

static bool has_land_defender(const struct player *pov, const struct tile *ctile)
{
    if (!ctile || !ctile->units) {
        return false;
    }
    unit_list_iterate(ctile->units, punit) {
        if (unit_owner(punit) == pov
            && is_military_unit(punit)
            && utype_move_type(unit_type_get(punit)) == UMT_LAND) {
            return true;
        }
    } unit_list_iterate_end;
    return false;
}

static bool has_visible_enemy_near(const struct player *pov, const struct tile *ctile)
{
    square_iterate(&(wld.map), ctile, 2, ptile) {
        if (real_map_distance(ctile, ptile) > 2) {
            continue;
        }
        if (!ptile->units || unit_list_size(ptile->units) == 0) {
            continue;
        }
        unit_list_iterate(ptile->units, punit) {
            struct player *owner = unit_owner(punit);
            if (owner != pov
                && pplayers_at_war(pov, owner)
                && is_military_unit(punit)
                && can_player_see_unit(pov, punit)) {
                return true;
            }
        } unit_list_iterate_end;
    } square_iterate_end;
    return false;
}

static const struct impr_type *find_growth_building(const struct city *pcity)
{
    improvement_iterate(pimprove) {
        if (!is_improvement(pimprove) || city_has_building(pcity, pimprove)) {
            continue;
        }
        if (get_potential_improvement_bonus(pimprove, pcity, EFT_SIZE_ADJ,
                                            RPT_CERTAIN, TRUE) > 0
            || get_potential_improvement_bonus(pimprove, pcity, EFT_SIZE_UNLIMIT,
                                               RPT_CERTAIN, TRUE) > 0) {
            return pimprove;
        }
    } improvement_iterate_end;
    return NULL;
}

static bool can_pick_research(const struct research *res)
{
    if (!res) {
        return false;
    }
    advance_iterate(padvance) {
        if (research_invention_state(res, advance_number(padvance)) == TECH_PREREQS_KNOWN) {
            return true;
        }
    } advance_iterate_end;
    return false;
}

static void add_entry(Advice *out, int *count, int max,
                      AdviceKind kind, AdviceTarget target,
                      int id, int x, int y,
                      const char *text, const char *hint)
{
    if (*count >= max) {
        return;
    }
    Advice *a = &out[(*count)++];
    a->kind = kind;
    a->target = target;
    a->id = id;
    a->x = x;
    a->y = y;
    fc_strlcpy(a->text, text, sizeof(a->text));
    fc_strlcpy(a->hint, hint, sizeof(a->hint));
}

int get_advice(Advice *out, int max)
{
    if (!out || max <= 0) {
        return 0;
    }
    if (map_is_empty() || server_state() == S_S_OVER || game.info.turn <= 0) {
        return 0;
    }
    struct player *pov = get_pov_player();
    if (!pov || !pov->is_alive) {
        return 0;
    }

    int count = 0;
    char text[64];
    char hint[96];

    // 1. Riots or disorder.
    city_list_iterate(pov->cities, pcity) {
        if (count >= max) return count;
        if (pcity->anarchy != 0 || city_unhappy(pcity)) {
            const char *name = city_name_get(pcity);
            fc_snprintf(text, sizeof(text), "Riots in %s", name ? name : "?");
            add_entry(out, &count, max, ADVICE_RIOTS, ADVICE_GO_CITY, pcity->id, -1, -1,
                      text, "Raise luxury in TAX, or make a worker an entertainer.");
        }
    } city_list_iterate_end;

    // 2. Visible enemy military unit at war within 2 tiles of an own city.
    city_list_iterate(pov->cities, pcity) {
        if (count >= max) return count;
        if (has_visible_enemy_near(pov, city_tile(pcity))) {
            const char *name = city_name_get(pcity);
            fc_snprintf(text, sizeof(text), "Enemies near %s", name ? name : "?");
            fc_snprintf(hint, sizeof(hint), "Move a defender or buy one in %s.", name ? name : "?");
            add_entry(out, &count, max, ADVICE_ENEMY_NEAR, ADVICE_GO_CITY, pcity->id, -1, -1,
                      text, hint);
        }
    } city_list_iterate_end;

    // 3. City starves within 3 turns.
    city_list_iterate(pov->cities, pcity) {
        if (count >= max) return count;
        if (pcity->surplus[O_FOOD] < 0) {
            int loss = -pcity->surplus[O_FOOD];
            int turns = (pcity->food_stock >= 0 ? pcity->food_stock / loss : 0) + 1;
            if (turns <= 3) {
                const char *name = city_name_get(pcity);
                fc_snprintf(text, sizeof(text), "%s starves in %d turn%s",
                            name ? name : "?", turns, turns == 1 ? "" : "s");
                add_entry(out, &count, max, ADVICE_STARVING, ADVICE_GO_CITY, pcity->id, -1, -1,
                          text, "Work tiles with more food, or adjust Citizens.");
            }
        }
    } city_list_iterate_end;

    // 4. City has no military land defender.
    city_list_iterate(pov->cities, pcity) {
        if (count >= max) return count;
        if (!has_land_defender(pov, city_tile(pcity))) {
            const char *name = city_name_get(pcity);
            fc_snprintf(text, sizeof(text), "%s has no defender", name ? name : "?");
            add_entry(out, &count, max, ADVICE_UNDEFENDED, ADVICE_GO_CITY, pcity->id, -1, -1,
                      text, "Move a land unit here or build a defender.");
        }
    } city_list_iterate_end;

    // 5. Treasury empty within 5 turns at present income.
    if (count < max) {
        int income = player_get_expected_income(pov);
        if (income < 0) {
            int loss = -income;
            int gold = pov->economic.gold;
            if (gold <= 0) {
                add_entry(out, &count, max, ADVICE_TREASURY, ADVICE_GO_RATES, -1, -1, -1,
                          "Treasury is empty", "Raise tax in TAX, or sell unused buildings.");
            } else {
                int turns = (gold + loss - 1) / loss;
                if (turns <= 5) {
                    fc_snprintf(text, sizeof(text), "Treasury empty in %d turn%s",
                                turns, turns == 1 ? "" : "s");
                    add_entry(out, &count, max, ADVICE_TREASURY, ADVICE_GO_RATES, -1, -1, -1,
                              text, "Raise tax in TAX, or sell unused buildings.");
                }
            }
        }
    }

    // 6. No research chosen, although one is possible.
    if (count < max) {
        const struct research *res = research_get(pov);
        if (res && (res->researching == A_UNSET || res->researching == A_NONE)
            && can_pick_research(res)) {
            add_entry(out, &count, max, ADVICE_NO_RESEARCH, ADVICE_GO_RESEARCH, -1, -1, -1,
                      "No research chosen", "Open RES and pick a technology to study.");
        }
    }

    // 7. City has no shield surplus.
    city_list_iterate(pov->cities, pcity) {
        if (count >= max) return count;
        if (pcity->surplus[O_SHIELD] <= 0) {
            const char *name = city_name_get(pcity);
            fc_snprintf(text, sizeof(text), "%s builds nothing", name ? name : "?");
            add_entry(out, &count, max, ADVICE_NO_PRODUCTION, ADVICE_GO_CITY, pcity->id, -1, -1,
                      text, "No shield surplus. Work hills, forests, or mines.");
        }
    } city_list_iterate_end;

    // 8. City is at size limit and needs a building to grow.
    city_list_iterate(pov->cities, pcity) {
        if (count >= max) return count;
        int size = city_size_get(pcity);
        if (!city_can_grow_to(pcity, size + 1)
            && get_current_construction_bonus(pcity, EFT_SIZE_ADJ, RPT_CERTAIN) <= 0
            && get_current_construction_bonus(pcity, EFT_SIZE_UNLIMIT, RPT_CERTAIN) <= 0) {
            const struct impr_type *need = find_growth_building(pcity);
            if (need) {
                const char *cname = city_name_get(pcity);
                const char *bname = improvement_name_translation(need);
                fc_snprintf(text, sizeof(text), "%s needs %s",
                            cname ? cname : "?", bname ? bname : "a building");
                fc_snprintf(hint, sizeof(hint), "Size limit %d reached. Build %s to grow.",
                            size, bname ? bname : "it");
                add_entry(out, &count, max, ADVICE_SIZE_LIMIT, ADVICE_GO_CITY, pcity->id, -1, -1,
                          text, hint);
            }
        }
    } city_list_iterate_end;

    // 9. Better government available while still under Despotism.
    if (count < max) {
        const struct government *cur = government_of_player(pov);
        const struct government *desp = government_by_rule_name("Despotism");
        if (cur && cur != game.government_during_revolution && cur == desp) {
            governments_iterate(pgov) {
                if (pgov != cur && pgov != game.government_during_revolution
                    && can_change_to_government(pov, pgov)) {
                    const char *old_name = government_name_translation(cur);
                    const char *new_name = government_name_translation(pgov);
                    fc_snprintf(hint, sizeof(hint), "Switch from %s to %s in GOV.",
                                old_name ? old_name : "?", new_name ? new_name : "?");
                    add_entry(out, &count, max, ADVICE_GOVERNMENT, ADVICE_GO_GOVERNMENT,
                              -1, -1, -1, "Better government available", hint);
                    break;
                }
            } governments_iterate_end;
        }
    }

    // 10. One line for all units with moves left and no orders.
    if (count < max) {
        int idle = 0;
        const struct unit *first = NULL;
        unit_list_iterate(pov->units, punit) {
            if (punit->moves_left > 0
                && !punit->done_moving
                && punit->activity == ACTIVITY_IDLE
                && !unit_has_orders(punit)
                && punit->ssa_controller == SSA_NONE
                && !unit_transported(punit)) {
                if (!first) {
                    first = punit;
                }
                idle++;
            }
        } unit_list_iterate_end;
        if (idle > 0 && first) {
            int ux = -1, uy = -1;
            index_to_native_pos(&ux, &uy, tile_index(unit_tile(first)));
            const char *uname = unit_name_translation(first);
            if (idle == 1) {
                fc_strlcpy(text, "1 unit waits for orders", sizeof(text));
            } else {
                fc_snprintf(text, sizeof(text), "%d units wait for orders", idle);
            }
            fc_snprintf(hint, sizeof(hint), "Go to %s to move or fortify it.",
                        uname ? uname : "the unit");
            add_entry(out, &count, max, ADVICE_IDLE_UNITS, ADVICE_GO_UNIT,
                      first->id, ux, uy, text, hint);
        }
    }

    return count;
}
