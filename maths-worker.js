import { VisionEncoderDecoderModel, AutoTokenizer, Tensor, env } from 'https://cdn.jsdelivr.net/npm/@huggingface/transformers@3.7.5/dist/transformers.min.js';

const MODEL = 'onnx-community/TexTeller3-ONNX';
const SIZE = 448;
const START = 0;
const MAX_TOKENS = 256;

env.allowLocalModels = false;
if (self.location.protocol === 'app:') env.useBrowserCache = false;

let loading = null;
function load() {
  if (!loading) {
    const files = new Map();
    const progress_callback = (p) => {
      if (p.status !== 'progress' || !p.total) return;
      files.set(p.file, [p.loaded, p.total]);
      let loaded = 0, total = 0;
      for (const [l, t] of files.values()) { loaded += l; total += t; }
      postMessage({ progress: loaded / total, total });
    };
    loading = Promise.all([
      VisionEncoderDecoderModel.from_pretrained(MODEL, { dtype: 'q4', device: 'wasm', progress_callback }),
      AutoTokenizer.from_pretrained(MODEL),
    ]);
    loading.catch(() => { loading = null; });
  }
  return loading;
}

let queue = Promise.resolve();
onmessage = ({ data: { id, pixels, warm } }) => {
  if (warm) {
    queue = queue.then(async () => {
      try {
        const [model] = await load();
        await model.generate({ inputs: new Tensor('float32', new Float32Array(SIZE * SIZE), [1, 1, SIZE, SIZE]), max_new_tokens: 2, decoder_start_token_id: START });
        postMessage({ warmed: true });
      } catch (err) {
        postMessage({ warmed: false, error: String(err?.message || err) });
      }
    });
    return;
  }
  queue = queue.then(async () => {
    try {
      const [model, tokenizer] = await load();
      const inputs = new Tensor('float32', pixels, [1, 1, SIZE, SIZE]);
      const out = await model.generate({ inputs, max_new_tokens: MAX_TOKENS, decoder_start_token_id: START });
      postMessage({ id, tex: tokenizer.batch_decode(out, { skip_special_tokens: true })[0] });
    } catch (err) {
      postMessage({ id, error: String(err?.message || err) });
    }
  });
};
