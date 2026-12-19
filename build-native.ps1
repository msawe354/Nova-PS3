$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
function Invoke-BuildStep {
    param([string]$Tool,[string[]]$Parameters)
    & $Tool @Parameters
    if($LASTEXITCODE -ne 0){ throw "$Tool returned $LASTEXITCODE" }
}
function Get-BuildArchive($url,$name,$hash) {
    $path="build/deps/$name"
    if(!(Test-Path $path)){Invoke-WebRequest $url -OutFile $path}
    if((Get-FileHash $path).Hash -ne $hash){throw "Unexpected archive hash for $name"}
    Invoke-BuildStep tar @('-xf',$path,'-C','build/deps')
}
New-Item -ItemType Directory -Force -Path build/deps,build/NOVA | Out-Null
Get-BuildArchive 'https://codeload.github.com/KhronosGroup/Vulkan-Headers/zip/refs/tags/v1.3.290' 'vk.zip' '918A8BB31B8312FD649FD1D1826443DA870F33F3187C16C4528AA94927409BAB'
Get-BuildArchive 'https://registry.npmjs.org/@webgpu/glslang/-/glslang-0.0.15.tgz' 'glslang.tgz' '7B193E085256435213B281D4782154EBBDF2C1EF1C8CB1D38CF75D8BE82D97F8'
Invoke-BuildStep node @('tools/shader.cjs','../build/deps/package/dist/node-devel/glslang.js')
Copy-Item build/texture.spv build/NOVA/
Invoke-BuildStep cmake @('-S','.','-B','build/release','-G','Ninja','-DCMAKE_BUILD_TYPE=Release','-DCMAKE_CXX_COMPILER=g++')
Invoke-BuildStep cmake @('--build','build/release','--target','nova','elf_tests','--parallel','2')
Copy-Item build/release/nova.exe build/NOVA/
Invoke-BuildStep g++ @('-std=c++23','-static','-Isrc','src/cpu/ppu/interpreter/PPUInterpreter.cpp','-I','build/deps/Vulkan-Headers-1.3.290/include','src/gpu/vulkan/VulkanDiagnostics.cpp','-o','build/NOVA/NovaVulkan.exe')
Copy-Item build/release/NovaPS3.exe build/NOVA/
Push-Location build/release
try {
    Invoke-BuildStep ./tests/elf_tests.exe @()
    Invoke-BuildStep ../NOVA/nova.exe @('--elf','nova-demo.elf')
} finally {Pop-Location}
Push-Location build/NOVA
try {
    Invoke-BuildStep ./NovaVulkan.exe @()
} finally {Pop-Location}
