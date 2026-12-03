# SoapyRSA documentation

SoapyRSA is a SoapySDR module that makes a Tektronix RSA507A (and the other RSA500A/600A/306 analyzers) an RX SDR.

## For users

- [user_guide.md](user_guide.md): installing, the Tektronix library and where it is looked for, GQRX, GNU Radio, SDR++,
  Python, the Soapy API mapping, connect and keep-alive, limits.
- [rsa507a.md](rsa507a.md): what the hardware and the vendor API do, and what was measured.

## For developers

- [development/architecture.md](development/architecture.md): layout, the module and the loader, the platform split,
  what does not throw.
- [development/building_and_testing.md](development/building_and_testing.md): presets, finding the Tektronix library,
  unit tests, Windows cross-compile, install, CI.
- [development/coding_style.md](development/coding_style.md): formatting, naming, static analysis, spell check, Markdown rules.
- [development/documentation.md](development/documentation.md): file headers, comments, which document says what.
