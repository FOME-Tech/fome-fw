#pragma once

#include "rusefi_types.h"
class ValueProvider3D;

struct AirmassResult {
	mass_t CylinderAirmass = 0;
	percent_t EngineLoadPercent = 100;
};

struct AirmassModelBase {
	virtual expected<AirmassResult> getAirmass(float rpm, bool postState) = 0;
};

class AirmassVeModelBase : public AirmassModelBase {
public:
	explicit AirmassVeModelBase(const ValueProvider3D* veTable);

	// Retrieve the user-calibrated volumetric efficiency from the table
	float getVe(float rpm, percent_t load, bool postState, VeTableType consumer) const;

	virtual float getVeImpl(float /*rpm*/, percent_t /*load*/) const;

protected:
	// Product of the VE blends that apply to this consumer, 1 when none do
	static float getBlendMultiplier(float rpm, float load, bool postState, VeTableType consumer);

private:
	const ValueProvider3D* const m_veTable;
};
