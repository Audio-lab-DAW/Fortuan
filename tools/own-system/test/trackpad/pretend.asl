// A MacBook's keyboard and trackpad as its own tables describe them, on a controller that pretend.c plays
DefinitionBlock ("", "SSDT", 2, "FORTUN", "PRETEND", 1)
{
    Scope (\_SB)
    {
        Device (SPIX)
        {
            Name (_HID, "FTNP0001")
            Method (_STA) { Return (0x0F) }
            Device (SPIT)
            {
                Name (_HID, "APP000D")
                Name (_GPE, 0x0A)
                Name (ON, Zero)
                Method (_STA) { Return (0x0F) }
                Method (UIST) { Return (Zero) }
                Method (SIST) { Return (ON) }
                Method (SIEN, 1, Serialized) { ON = Arg0 }
                Name (_CRS, ResourceTemplate ()
                {
                    SpiSerialBusV2 (0x0000, PolarityLow, FourWireMode, 0x08, ControllerInitiated, 0x007A1200,
                        ClockPolarityLow, ClockPhaseFirst, "\\_SB.SPIX", 0x00, ResourceConsumer,, Exclusive,)
                })
            }
        }
    }
}
