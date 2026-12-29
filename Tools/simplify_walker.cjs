// Offline simplifier for the background crowd. Input is little-endian.
const { MeshoptSimplifier } = require('meshoptimizer');
const count = Number(process.argv[2]), ratio = Number(process.argv[3]);
const input = Uint8Array.from(require('fs').readFileSync(0)).buffer;
const positions = new Float32Array(input, 0, count*3);
const normals = new Float32Array(input, count*12, count*3);
const uv = new Float32Array(input, count*24, count*2);
const triangles = new Uint32Array(input, count*32);
const attributes = new Float32Array(count*5);
for (let i=0; i<count; i++) {
    attributes.set(normals.subarray(i*3,i*3+3), i*5);
    attributes.set(uv.subarray(i*2,i*2+2), i*5+3);
}
MeshoptSimplifier.ready.then(() => {
    const [indices] = MeshoptSimplifier.simplifyWithAttributes(
        triangles, positions, 3, attributes, 5, [.008,.008,.008,.1,.1], null,
        3*Math.floor(triangles.length*ratio/3), .018);
    process.stdout.write(Buffer.from(indices.buffer,indices.byteOffset,indices.byteLength));
});
