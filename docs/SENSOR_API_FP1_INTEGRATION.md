# Sensor API FP1 integration notes

Target: Nokia N95 / N95 8GB, S60 3rd Edition FP1 (Symbian OS 9.2).

## Current build status

The normal N-PSX target intentionally does not link `RRSensorApi.lib`. The Sensor API is not yet enabled because the genuine FP1 SDK header and import library have not been recovered. Do not create placeholder `.h`, `.lib`, or `.dso` files.

## Verified legacy API usage

The Nokia/PyS60 sensor extension in `fedor4ever/pys60` demonstrates these API calls:

- `CRRSensorApi::FindSensorsL(RArray<TRRSensorInfo>&)` to enumerate sensors.
- `CRRSensorApi::NewL(TRRSensorInfo)` to create a sensor object.
- `CRRSensorApi::AddDataListener(MRRSensorDataListener*)` to receive events.
- `CRRSensorApi::RemoveDataListener()` before releasing the sensor object.
- Listener callback: `HandleDataEventL(TRRSensorInfo, TRRSensorEvent)`.
- Event values are exposed as `iSensorData1`, `iSensorData2`, and `iSensorData3`.

Reference implementation:
https://github.com/fedor4ever/pys60/blob/master/ext/amaretto/sensor/src/sensormodule.cpp

## Integration rules

1. Keep Sensor API behind a dedicated FP1-only build option; the default build must not include its header or import library.
2. Enumerate sensors at runtime. Do not assume an accelerometer ID or category without checking the actual device result.
3. Keep one listener associated with one sensor object. The reference implementation warns that repeated listener registration on the same sensor object can panic; create a fresh sensor object when reconnecting if needed.
4. Remove the listener and destroy the sensor object during shutdown.
5. Convert the three event axes to the orientation/input layer only after confirming the device's units and axis mapping. Do not assume milli-g scaling without measuring it.
6. Keep physical key input available regardless of sensor availability.
7. The reference implementation excludes the sensor extension from the WINSCW emulator build because the emulator import library is missing. Validate on real N95 hardware.

## N-PSX orientation behavior

`COrientation::OnAccel()` already contains a hysteresis/stability filter for portrait, landscape, and flipped landscape. It must only receive normalized values after the adapter confirms the actual sensor units and axis orientation. Until the real SDK payload is available, `COrientation::HasSensor()` remains false and automatic mode falls back to landscape.
