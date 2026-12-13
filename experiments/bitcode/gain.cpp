struct Block {
    const float* input;
    float* output;
    unsigned int frames;
    float gain;
};

extern "C" void kotone_probe(const Block* block) {
    const auto b = *block;
    for (unsigned int i = 0; i < b.frames; ++i)
        b.output[i] = b.input[i] * b.gain;
}
