# ROYAL AUDIO PROCESSOR V1.1.1 (Fixed for Windows + JUCE 8.0.6)

ไฟล์ชุดนี้แก้ไขปัญหาที่ทำให้ `ROYAL_AUDIO_PROCESSOR_V1_1_source.zip` เดิม compile ไม่ผ่านบน Windows / JUCE 8.0.6 พร้อมปรับปรุง audio engine ให้ปลอดภัยสำหรับการใช้งานจริง

## รายการที่แก้ไขจาก V1.1
1. **`CMakeLists.txt`**: เพิ่ม `juce_generate_juce_header(ROYAL_AUDIO_PROCESSOR)` เพื่อให้ `#include <JuceHeader.h>` ใช้งานได้จริง
2. **`AudioEngine.h / .cpp`**:
   - ลบ `audioDeviceIOCallback(...) override` ที่ถูกถอดออกจาก `juce::AudioIODeviceCallback` ใน JUCE 8 (เหลือเฉพาะ `audioDeviceIOCallbackWithContext`)
   - เปลี่ยนจาก `Coefficients::makePeakFilter` (ที่ heap-allocate บน audio thread) เป็น `juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter` แบบ non-allocating
   - ใช้ `device->getCurrentBufferSizeSamples()` แทนค่าคงที่ `2048`
   - เพิ่ม `juce::ScopedNoDenormals` และ soft limiter (`std::tanh`) ป้องกัน clipping/NaN
   - ปรับ spectrum เป็นสเกล dB (`-72 dB` ถึง `0 dB`)
3. **`MainComponent.h / .cpp`**:
   - แก้ `addAudioDeviceCallback(&engine, nullptr)` → `addAudioCallback(&engine)`
   - แก้ `removeAudioDeviceCallback(&engine)` → `removeAudioCallback(&engine)`
   - แก้ `juce::Font(...)` เป็น `juce::Font(juce::FontOptions(...))` เพื่อไม่ติด deprecation ใน JUCE 8
   - เปลี่ยน `static bool bypassed` เป็น member variable `bypassEnabled`
   - เพิ่มป้ายความถี่ (20 – 20k) ใต้ slider ทั้ง 31 แบนด์, ปุ่ม `FLAT (0 dB)` และ double-click เพื่อรีเซ็ตเป็น 0 dB
4. **`Main.cpp`**: เพิ่ม `setResizeLimits(960, 620, 3840, 2160)`

## วิธี Build เป็นไฟล์ `.exe` บน Windows 10/11
### วิธีที่ 1: Build บนเครื่อง Windows (PowerShell)
ติดตั้ง: Visual Studio 2022 (Desktop development with C++), CMake 3.22+, Git
```powershell
.\build_windows.ps1
```
ไฟล์ `.exe` จะอยู่ที่:
`build\ROYAL_AUDIO_PROCESSOR_artefacts\Release\ROYAL AUDIO PROCESSOR.exe`

### วิธีที่ 2: Build บน GitHub Actions (ไม่ต้องลง Visual Studio)
อัปโหลดไฟล์ทั้งหมดในโฟลเดอร์นี้ขึ้น GitHub repository แล้วไปที่แท็บ **Actions → Build Windows EXE → Run workflow** รอประมาณ 5–10 นาที แล้วดาวน์โหลดไฟล์ `.exe` จาก Artifacts
