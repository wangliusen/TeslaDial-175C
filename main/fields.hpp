#pragma once
#include "model.hpp"
#include "vehicle.pb.h"
#include <cmath>
namespace dial {
inline int measured(double v, int max, double factor = 1.0) {
    v *= factor;
    return std::isfinite(v) && v >= 0 && v <= max ? int(v + 0.5) : missing;
}
inline Drive speedAndGear(const CarServer_DriveState &a) {
    Drive d;
    if (a.has_shift_state) {
        switch (a.shift_state.which_type) {
        case CarServer_ShiftState_P_tag:
            d.gear = 'P';
            break;
        case CarServer_ShiftState_R_tag:
            d.gear = 'R';
            break;
        case CarServer_ShiftState_N_tag:
            d.gear = 'N';
            break;
        case CarServer_ShiftState_D_tag:
            d.gear = 'D';
            break;
        }
    }
    if (a.which_optional_speed_float)
        d.speed = measured(a.optional_speed_float.speed_float, 500, 1.609344);
    if (d.speed == missing && a.which_optional_speed)
        d.speed = measured(a.optional_speed.speed, 500, 1.609344);
    return d;
}
inline Drive driveOf(const CarServer_DriveState &a) {
    Drive d = speedAndGear(a);
    if (a.which_optional_power)
        d.power = a.optional_power.power;
    if (a.which_optional_odometer_in_hundredths_of_a_mile)
        d.odometer = measured(a.optional_odometer_in_hundredths_of_a_mile.odometer_in_hundredths_of_a_mile,
                              10000000, 0.01609344);
    if (a.which_optional_active_route_miles_to_arrival)
        d.tripKm =
            measured(a.optional_active_route_miles_to_arrival.active_route_miles_to_arrival, 100000, 1.609344);
    if (a.which_optional_active_route_minutes_to_arrival)
        d.minutes =
            measured(a.optional_active_route_minutes_to_arrival.active_route_minutes_to_arrival, 100000);
    if (a.which_optional_active_route_energy_at_arrival)
        d.arrival = measured(a.optional_active_route_energy_at_arrival.active_route_energy_at_arrival, 100);
    d.exactZero =
        d.speed == 0 && (a.which_optional_speed_float && std::isfinite(a.optional_speed_float.speed_float)
                             ? a.optional_speed_float.speed_float == 0
                             : (a.which_optional_speed && a.optional_speed.speed == 0));
    return d;
}
inline Energy batteryAndRange(const CarServer_ChargeState &a) {
    Energy e;
    if (a.which_optional_battery_level)
        e.soc = measured(a.optional_battery_level.battery_level, 100);
    // Some replies carry only usable SOC. A real zero is a valid reading.
    if (e.soc == missing && a.which_optional_usable_battery_level)
        e.soc = measured(a.optional_usable_battery_level.usable_battery_level, 100);
    if (a.which_optional_battery_range)
        e.km = measured(a.optional_battery_range.battery_range, 3000, 1.609344);
    // Prefer the normal rated range. Only fall back to a vehicle-provided
    // estimate, never extrapolate kilometers from the percentage.
    if (e.km == missing && a.which_optional_est_battery_range)
        e.km = measured(a.optional_est_battery_range.est_battery_range, 3000, 1.609344);
    return e;
}
inline Energy energyOf(const CarServer_ChargeState &a) {
    Energy e = batteryAndRange(a);
    if (a.which_optional_charger_power)
        e.kw = measured(a.optional_charger_power.charger_power, 2000);
    if (a.which_optional_minutes_to_full_charge)
        e.minutes = measured(a.optional_minutes_to_full_charge.minutes_to_full_charge, 100000);
    if (a.which_optional_charge_limit_soc)
        e.limit = measured(a.optional_charge_limit_soc.charge_limit_soc, 100);
    e.charging =
        a.has_charging_state && a.charging_state.which_type == CarServer_ChargeState_ChargingState_Charging_tag;
    return e;
}
inline std::array<int, 4> pressuresOf(const CarServer_TirePressureState &a) {
    return {
        a.which_optional_tpms_pressure_fl ? measured(a.optional_tpms_pressure_fl.tpms_pressure_fl, 1000, 100)
                                          : missing,
        a.which_optional_tpms_pressure_fr ? measured(a.optional_tpms_pressure_fr.tpms_pressure_fr, 1000, 100)
                                          : missing,
        a.which_optional_tpms_pressure_rl ? measured(a.optional_tpms_pressure_rl.tpms_pressure_rl, 1000, 100)
                                          : missing,
        a.which_optional_tpms_pressure_rr ? measured(a.optional_tpms_pressure_rr.tpms_pressure_rr, 1000, 100)
                                          : missing};
}
inline Doors doorsOf(const CarServer_ClosuresState &a) {
    Doors d;
    auto add = [&](int i, bool known, bool open) {
        if (known) {
            d.known |= 1 << i;
            if (open)
                d.open |= 1 << i;
        }
    };
    add(0, a.which_optional_door_open_driver_front != 0,
        a.which_optional_door_open_driver_front && a.optional_door_open_driver_front.door_open_driver_front);
    add(1, a.which_optional_door_open_passenger_front != 0,
        a.which_optional_door_open_passenger_front &&
            a.optional_door_open_passenger_front.door_open_passenger_front);
    add(2, a.which_optional_door_open_driver_rear != 0,
        a.which_optional_door_open_driver_rear && a.optional_door_open_driver_rear.door_open_driver_rear);
    add(3, a.which_optional_door_open_passenger_rear != 0,
        a.which_optional_door_open_passenger_rear &&
            a.optional_door_open_passenger_rear.door_open_passenger_rear);
    add(4, a.which_optional_door_open_trunk_front != 0,
        a.which_optional_door_open_trunk_front && a.optional_door_open_trunk_front.door_open_trunk_front);
    add(5, a.which_optional_door_open_trunk_rear != 0,
        a.which_optional_door_open_trunk_rear && a.optional_door_open_trunk_rear.door_open_trunk_rear);
    return d;
}
inline Cabin cabinOf(const CarServer_ClimateState &a) {
    Cabin c;
    auto temp = [](float v) {
        return std::isfinite(v) && v >= -90 && v <= 130 ? int(std::lround(v * 10.0f)) : missing;
    };
    if (a.which_optional_inside_temp_celsius)
        c.inside = temp(a.optional_inside_temp_celsius.inside_temp_celsius);
    if (a.which_optional_outside_temp_celsius)
        c.outside = temp(a.optional_outside_temp_celsius.outside_temp_celsius);
    if (a.which_optional_battery_heater)
        c.heater = a.optional_battery_heater.battery_heater ? 1 : 0;
    if (a.which_optional_battery_heater_no_power && a.optional_battery_heater_no_power.battery_heater_no_power)
        c.heater = 2;
    c.preparing = a.which_optional_is_preconditioning && a.optional_is_preconditioning.is_preconditioning;
    return c;
}
inline TireFlags tireFlagsOf(const CarServer_TirePressureState &a) {
    TireFlags flags;
    if (a.which_optional_tpms_hard_warning_fl && a.optional_tpms_hard_warning_fl.tpms_hard_warning_fl)
        flags.hard |= 1 << 0;
    if (a.which_optional_tpms_soft_warning_fl && a.optional_tpms_soft_warning_fl.tpms_soft_warning_fl)
        flags.soft |= 1 << 0;
    if (a.which_optional_tpms_hard_warning_fr && a.optional_tpms_hard_warning_fr.tpms_hard_warning_fr)
        flags.hard |= 1 << 1;
    if (a.which_optional_tpms_soft_warning_fr && a.optional_tpms_soft_warning_fr.tpms_soft_warning_fr)
        flags.soft |= 1 << 1;
    if (a.which_optional_tpms_hard_warning_rl && a.optional_tpms_hard_warning_rl.tpms_hard_warning_rl)
        flags.hard |= 1 << 2;
    if (a.which_optional_tpms_soft_warning_rl && a.optional_tpms_soft_warning_rl.tpms_soft_warning_rl)
        flags.soft |= 1 << 2;
    if (a.which_optional_tpms_hard_warning_rr && a.optional_tpms_hard_warning_rr.tpms_hard_warning_rr)
        flags.hard |= 1 << 3;
    if (a.which_optional_tpms_soft_warning_rr && a.optional_tpms_soft_warning_rr.tpms_soft_warning_rr)
        flags.soft |= 1 << 3;
    return flags;
}
} // namespace dial
