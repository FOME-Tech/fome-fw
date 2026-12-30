/*
 * @file traction_control.cpp
 *
 * @see traction_control.h
 */

#include "pch.h"

#include "traction_control.h"
#include "gppwm_channel.h"

namespace {
// A wheel's speed, and how fast it's changing if its sensor tracks that
struct Wheel {
	float speed;
	expected<float> rate;
};
} // namespace

static expected<Wheel> readWheel(SensorType type) {
	auto speed = Sensor::get(type);

	if (!speed) {
		return unexpected;
	}

	return Wheel{speed.Value, Sensor::getRate(type)};
}

// Combine two wheel-speed sensors into one axle speed, degrading to whichever single wheel is valid
// (one dead sensor). unexpected only when neither wheel reads. useFastest takes the faster wheel
// instead of the mean: on an open diff a peeling wheel runs away in speed while the planted one
// stays put, so the mean halves the slip and hides the event - max() catches it. Wheel speed is a
// velocity (additive), so the mean is the arithmetic mean; a geometric/harmonic mean would bias
// toward the slower wheel, the wrong direction for peel detection. The rate follows the speed.
static expected<Wheel> combinePair(SensorType a, SensorType b, bool useFastest) {
	auto wa = readWheel(a);
	auto wb = readWheel(b);

	if (wa && wb) {
		if (useFastest) {
			return wa.Value.speed >= wb.Value.speed ? wa : wb;
		}

		expected<float> rate = unexpected;
		if (wa.Value.rate && wb.Value.rate) {
			rate = (wa.Value.rate.Value + wb.Value.rate.Value) / 2;
		}

		return Wheel{(wa.Value.speed + wb.Value.speed) / 2, rate};
	}
	if (wa) {
		return wa;
	}
	if (wb) {
		return wb;
	}
	return unexpected;
}

static TractionController::SlipInfo makeSlip(const Wheel& driven, const Wheel& reference) {
	expected<float> slipSpeedRate = unexpected;
	if (driven.rate && reference.rate) {
		slipSpeedRate = driven.rate.Value - reference.rate.Value;
	}

	float slip = (driven.speed - reference.speed) / reference.speed * 100;
	return {slip, driven.speed, reference.speed, slipSpeedRate};
}

// Slip of one side of the car: its driven wheel against the undriven wheel in line with it. In a
// corner both wheels on one side run at nearly the same radius, so the inside/outside speed
// difference (track / radius, ~15% in a 10 m hairpin) cancels. What's left is the rear running
// slightly inside the front, about wheelbase^2 / (2 radius^2): ~3% at 10 m, reading as a little
// less slip, the safe direction.
static expected<TractionController::SlipInfo> sideSlip(SensorType driven, SensorType reference) {
	auto d = readWheel(driven);
	auto r = readWheel(reference);

	if (!d || !r || r.Value.speed <= 0) {
		return unexpected;
	}

	return makeSlip(d.Value, r.Value);
}

expected<TractionController::SlipInfo> TractionController::getSlip() const {
	auto& cfg = engineConfiguration->tractionControl;

	// drivenAxleIsFront: true = Front, false = Rear. The opposite (undriven) axle is the slip reference.
	bool frontDriven = cfg.drivenAxleIsFront;

	SensorType drivenL = frontDriven ? SensorType::WheelSpeedLF : SensorType::WheelSpeedLR;
	SensorType drivenR = frontDriven ? SensorType::WheelSpeedRF : SensorType::WheelSpeedRR;
	SensorType refL = frontDriven ? SensorType::WheelSpeedLR : SensorType::WheelSpeedLF;
	SensorType refR = frontDriven ? SensorType::WheelSpeedRR : SensorType::WheelSpeedRF;

	// The undriven axle is free-rolling with both wheels near-equal, so its mean is the vehicle's
	// speed. It gates arming in every mode.
	auto reference = combinePair(refL, refR, false);

	// No ground truth, or too slow to define a meaningful slip ratio: disarm.
	if (!reference) {
		return unexpected;
	}
	if (reference.Value.speed <= 0 || reference.Value.speed < cfg.minimumSpeed) {
		return unexpected;
	}

	if (cfg.drivenSlipMode == DrivenSlipMode::SameSide) {
		// Whichever side slips more. A side with a dead wheel drops out and the other side carries on.
		auto left = sideSlip(drivenL, refL);
		auto right = sideSlip(drivenR, refR);

		if (left && right) {
			return left.Value.slipPercent >= right.Value.slipPercent ? left : right;
		}
		if (left) {
			return left;
		}
		if (right) {
			return right;
		}

		// Neither side has both of its wheels: fall back to comparing the axles
	}

	auto driven = combinePair(drivenL, drivenR, cfg.drivenSlipMode == DrivenSlipMode::Fastest);
	if (!driven) {
		return unexpected;
	}

	return makeSlip(driven.Value, reference.Value);
}

float TractionController::getTargetSlip(float refSpeed) {
	// X axis is an optional trim source (e.g. a driver "TC dial"); unset reads 0 -> first column.
	float trim = readGppwmChannel(engineConfiguration->tractionControl.slipTargetYAxis).value_or(0);
	slipTargetYAxisValue = trim;

	// Table is indexed [speed][trim]: speed is the row (Y) axis, trim the column (X).
	float target = interpolate3d(
			config->slipTargetTable, config->slipTargetSpeedBins, refSpeed, config->slipTargetTrimBins, trim);

	return std::clamp<float>(target, 0, engineConfiguration->tractionControl.slipTargetMax);
}

expected<float> TractionController::disarm() {
	m_armed = false;
	axleTorqueLimit = 0;
	engineTorqueLimit = 0;
	m_releasePhase = ReleasePhase::None;
	return unexpected;
}

expected<float> TractionController::getTorqueLimit(float torqueRequested) {
	auto& cfg = engineConfiguration->tractionControl;

	if (!engineConfiguration->enableTractionControl) {
		return disarm();
	}

	// Braking: the driver isn't asking for drive torque, and ABS pulls the undriven wheels well below
	// road speed, which reads as huge slip on the driven axle. Stand down. Re-arming starts released,
	// with no cut carried over.
	if (engine->engineState.brakePedalState) {
		return disarm();
	}

	// Slip needs a valid reference axle; the axle<->engine conversion needs a known gear ratio.
	// Either missing means there's nothing safe to publish - disarm.
	auto slip = getSlip();
	auto ratio = engine->module<GearDetector>()->getTotalRatioInCurrentGear();
	if (!slip || !ratio) {
		return disarm();
	}

	slipMeasured = slip.Value.slipPercent;
	drivenSpeed = slip.Value.drivenSpeed;
	referenceSpeed = slip.Value.referenceSpeed;

	const float dt = FAST_CALLBACK_PERIOD_MS / 1000.0f;

	// The whole controller lives in the axle domain (gear-independent), so convert the engine-domain request to
	// axle-domain so we can use it as the upper limit for the traction control output
	float axleDemand = torqueRequested * ratio.Value;

	// Target a slip *ratio* (peak grip sits at a roughly constant ratio, independent of speed) but
	// control on slip *speed* in kph. The plant gain from axle torque to slip speed is r / I_eff -
	// independent of vehicle speed - whereas the gain to slip ratio carries a 1/v from the percent
	// normalization. Converting the ratio target to a speed setpoint moves that 1/v into the
	// setpoint, where it cancels exactly, leaving the loop gain speed-independent. So the PID gains
	// are axle-Nm per kph and need no speed scheduling.
	float targetPct = getTargetSlip(slip.Value.referenceSpeed);
	slipTarget = targetPct;

	float slipSpeed = slip.Value.drivenSpeed - slip.Value.referenceSpeed; // kph
	float targetSpeed = targetPct * slip.Value.referenceSpeed * 0.01f;	  // kph

	if (!m_slipPid.isSame(&cfg.slipPid)) {
		m_slipPid.initPidClass(&cfg.slipPid);
		m_armed = false;
	}

	// On the arm transition (disarmed last tick) start released and tracking the rail, with no
	// carried-over cut.
	if (!m_armed) {
		m_released = true;
		m_prevCut = 0;
		m_belowTargetSec = 0;
		m_armed = true;
	}

	// How fast slip speed is changing, from the wheel sensors' own rates. The wheel speeds update
	// slower than this loop, so differencing slip here would give zero on most ticks and a spike when
	// a reading lands. With no rate available, D does nothing.
	float slipRateValue = slip.Value.slipSpeedRate.value_or(0); // kph/s
	slipRate = std::clamp(slipRateValue, -3000.0f, 3000.0f);	// the log channel's range

	// Dynamic anti-windup: the integrator can't wind above the live axle demand (idle-PID pattern).
	// When the request falls - or an upshift drops the ratio - iTermMax falls with it.
	m_slipPid.iTermMax = axleDemand;
	m_slipPid.iTermMin = 0;
	// error = targetSpeed - slipSpeed. D on -slipRate anticipates a fast onset, with no derivative
	// kick when the target moves.
	m_slipPid.setDTermOverride(-slipRateValue);

	// Conditional integration. While TC isn't actually limiting (last cycle's output sat at the
	// rail), pin the integrator to the rail so the released ceiling tracks the pedal with zero lag:
	// a fast tip-in is followed immediately instead of being clipped while the integral catches up.
	// P and D can still pull the output below the rail this same tick to start a bite; once it's
	// limiting we stop pinning and let the integrator hold the cut. This is clamping anti-windup
	// against the driver-demand rail.
	if (m_released) {
		m_slipPid.iTerm = axleDemand;
	}

	auto rawAxle = m_slipPid.getOutput(targetSpeed, slipSpeed, dt);
	if (!rawAxle) {
		return disarm();
	}

	float rawCeiling = std::clamp<float>(rawAxle.Value, 0, axleDemand);

	// Rate-limit the cut depth (gap below the rail), not the absolute ceiling. Expressed relative to
	// the rail, a moving rail (tip-in / upshift) produces no artificial motion, so the limit only
	// ever shapes the slip-driven cut: grow fast (bite, engageRate default unlimited), shrink slowly
	// (handback, releaseRate) so a wheel hooking up doesn't dump torque back and re-break traction.
	float rawCut = axleDemand - rawCeiling;

	// Handback. Once slip is back under target, hold the cut for releaseHoldTime - a few cycles of
	// wheel hop, which swings slip above and below target every ~40 ms - then hand all of it back at
	// releaseRate. Left to the PID, the handback would run at I * (target - slip), which is tiny when
	// slip sits just under a target of a few kph: the cut lingers for seconds.
	bool belowTarget = slipSpeed < targetSpeed;
	m_belowTargetSec = belowTarget ? m_belowTargetSec + dt : 0;

	bool limiting = m_prevCut > 0;
	bool handingBack = limiting && belowTarget && m_belowTargetSec * 1000 >= cfg.releaseHoldTime;
	bool holding = limiting && belowTarget && !handingBack;

	float wantedCut = rawCut;
	if (handingBack) {
		wantedCut = 0;
	} else if (holding) {
		wantedCut = std::max(rawCut, m_prevCut);
	}

	float cut = limitRateOfChange(wantedCut, m_prevCut, cfg.engageRate, cfg.releaseRate, dt);
	m_prevCut = cut;

	if (holding || handingBack) {
		// The ceiling came from the hold/handback, not the PID. Bring the integrator to it, so if slip
		// comes back the next bite starts from where the ceiling actually is.
		m_slipPid.iTerm = axleDemand - cut;
	}

	m_releasePhase = ReleasePhase::None;
	if (handingBack) {
		m_releasePhase = ReleasePhase::HandingBack;
	} else if (holding) {
		m_releasePhase = ReleasePhase::Holding;
	}

	float axleCeiling = axleDemand - cut;
	// Released next tick iff we're back at the rail (no cut), i.e. TC isn't limiting.
	m_released = cut <= 0;
	axleTorqueLimit = axleCeiling;

	// Back to the engine domain for arbitration, with the stall floor applied as an engine-domain
	// clamp (a minimum-RPM concern, not an axle one).
	float engineCeiling = std::max(axleCeiling / ratio.Value, (float)cfg.engineTorqueFloor);
	engineTorqueLimit = engineCeiling;

	return engineCeiling;
}
