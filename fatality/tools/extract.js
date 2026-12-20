// Распаковка юзерского дампа: node tools/extract.js <rar> <outdir>
// (node-unrar-js; имя файла в rar — f.fileHeader.name, не f.file.path)
const fs = require('fs');
const { createExtractorFromFile } = require('node-unrar-js');

async function main() {
    const [rar, outdir] = process.argv.slice(2);
    if (!rar || !outdir) {
        console.error('usage: extract.js <rar> <outdir>');
        process.exit(2);
    }
    fs.mkdirSync(outdir, { recursive: true });
    const extractor = await createExtractorFromFile({
        filepath: rar,
        targetPath: outdir,
    });
    const res = await extractor.extract();
    if (res.errors && res.errors.length) {
        console.error('ошибки распаковки:', res.errors);
        process.exit(1);
    }
    for (const f of res.files || []) {
        console.log('извлечено:', f.fileHeader.name);
    }
}

main().catch((e) => {
    console.error(e);
    process.exit(1);
});
