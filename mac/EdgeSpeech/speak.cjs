const { readFileSync } = require('node:fs');
const { MsEdgeTTS, OUTPUT_FORMAT } = require('msedge-tts');

async function main() {
    const { text, voice, directory } = JSON.parse(readFileSync(0, 'utf8'));
    const client = new MsEdgeTTS();
    const timeout = setTimeout(() => {
        client.close();
        console.error('微软语音连接超时');
        process.exit(1);
    }, 45000);
    try {
        await client.setMetadata(voice, OUTPUT_FORMAT.AUDIO_24KHZ_48KBITRATE_MONO_MP3);
        const audio = await client.toFile(directory, text);
        process.stdout.write(JSON.stringify({ path: audio.audioFilePath }));
    } finally {
        clearTimeout(timeout);
        client.close();
    }
}

main().catch((error) => {
    console.error(error.message);
    process.exitCode = 1;
});
