// Runs beside the page: hands on what the microphone hears, a tenth of a second at a time, without a gap
registerProcessor('listen', class extends AudioWorkletProcessor {
  constructor() { super(); this.buf = new Float32Array(Math.round(sampleRate / 10)); this.at = 0; }
  process([input]) {
    const x = input[0];
    if (!x) return true;
    for (let i = 0; i < x.length; i++) {
      this.buf[this.at++] = x[i];
      if (this.at === this.buf.length) { this.port.postMessage(this.buf); this.buf = new Float32Array(this.buf.length); this.at = 0; }
    }
    return true;
  }
});
