// Run from the project root with @webgpu/glslang 0.0.15.
const fs = require('fs');
const compiler = require(process.argv[2] || '@webgpu/glslang')();
const code = compiler.compileGLSL(fs.readFileSync('shaders/compute/texture_unswizzle.comp','utf8'),'compute');
fs.writeFileSync('build/texture.spv',Buffer.from(code.buffer,code.byteOffset,code.byteLength));
