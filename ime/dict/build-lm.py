"""
Compile fcitx/libime lm_sc.arpa (.tar.zst or plain .arpa) into a compact,
zero-parse binary 3-gram language model: ime/dict/lm.bin (TRLM v1).

Usage:
  python ime/dict/build-lm.py <input.tar.zst|lm_sc.arpa> [output.bin]
"""
import compression.zstd as zstd
import tarfile
import struct
import array
import re
import sys
import time
import os

HAN = re.compile(r'^[\u3400-\u9fff]+$')
SCALE = 2000.0
KEEP_SPECIAL = {'<s>', '</s>', '<unk>', '。', '，'}


def quant(val: float) -> int:
    q = int(round(val * SCALE))
    if q < -32767:
        return -32767
    if q > 32767:
        return 32767
    return q


def iter_arpa_lines(path: str):
    if path.endswith('.tar.zst'):
        with zstd.open(path, 'rb') as zf:
            with tarfile.open(fileobj=zf, mode='r|') as tf:
                for member in tf:
                    if member.isfile():
                        f = tf.extractfile(member)
                        for raw in f:
                            yield raw.decode('utf8', 'ignore')
                        return
    else:
        with open(path, 'r', encoding='utf8', errors='ignore') as f:
            for line in f:
                yield line


def align4(n: int) -> int:
    return (n + 3) & ~3


def main():
    if len(sys.argv) < 2:
        print('Usage: python build-lm.py <lm_sc.arpa.tar.zst> [out.bin]')
        sys.exit(1)
    src = sys.argv[1]
    out_path = sys.argv[2] if len(sys.argv) >= 3 else os.path.join(os.path.dirname(__file__), 'lm.bin')
    t0 = time.time()

    # Pass 1: parse 1-grams, 2-grams, 3-grams in one streaming pass!
    # Keep only Chinese words plus <s>, </s>, <unk>.
    sec = 0
    u1_words = []
    u1_prob = []
    u1_bow = []
    word_to_raw = {}

    # Temporary buckets by raw w1 id for bigrams; and by (w1, w2) for trigrams
    bg_by_w1 = []  # list of list of (w2_raw, prob_q, bow_q)
    tg_raw = []    # list of (w1_raw, w2_raw, w3_raw, prob_q) -- packed as parallel arrays to save RAM
    tg_w1 = array.array('I')
    tg_w2 = array.array('I')
    tg_w3 = array.array('I')
    tg_p = array.array('h')

    min_v = 0.0
    max_v = 0.0

    for line in iter_arpa_lines(src):
        line = line.strip()
        if not line:
            continue
        if line[0] == '\\':
            if line == '\\1-grams:':
                sec = 1
            elif line == '\\2-grams:':
                sec = 2
                n1 = len(u1_words)
                print(f'1-grams parsed: {n1} ({time.time()-t0:.1f}s)', flush=True)
                bg_by_w1 = [[] for _ in range(n1)]
            elif line == '\\3-grams:':
                sec = 3
                print(f'2-grams parsed: {sum(len(b) for b in bg_by_w1)} ({time.time()-t0:.1f}s)', flush=True)
            elif line == '\\end\\':
                break
            continue
        if sec == 0:
            continue
        parts = line.split('\t')
        if len(parts) < 2:
            continue
        p = float(parts[0])
        if p < min_v:
            min_v = p
        if p > max_v:
            max_v = p
        toks = parts[1].split(' ')
        if sec == 1:
            w = toks[0]
            if w not in KEEP_SPECIAL and not HAN.match(w):
                continue
            bow = float(parts[2]) if len(parts) > 2 else 0.0
            if bow < min_v:
                min_v = bow
            if bow > max_v:
                max_v = bow
            idx = len(u1_words)
            word_to_raw[w] = idx
            u1_words.append(w)
            u1_prob.append(quant(p))
            u1_bow.append(quant(bow))
        elif sec == 2:
            if len(toks) != 2:
                continue
            i1 = word_to_raw.get(toks[0])
            if i1 is None:
                continue
            i2 = word_to_raw.get(toks[1])
            if i2 is None:
                continue
            bow = float(parts[2]) if len(parts) > 2 else 0.0
            bg_by_w1[i1].append((i2, quant(p), quant(bow)))
        elif sec == 3:
            if len(toks) != 3:
                continue
            i1 = word_to_raw.get(toks[0])
            if i1 is None:
                continue
            i2 = word_to_raw.get(toks[1])
            if i2 is None:
                continue
            i3 = word_to_raw.get(toks[2])
            if i3 is None:
                continue
            tg_w1.append(i1)
            tg_w2.append(i2)
            tg_w3.append(i3)
            tg_p.append(quant(p))

    n1 = len(u1_words)
    print(f'3-grams parsed: {len(tg_w1)} ({time.time()-t0:.1f}s), value range=[{min_v:.3f}, {max_v:.3f}]', flush=True)

    # Sort unigrams by probability descending (special tokens still get valid IDs)
    order = sorted(range(n1), key=lambda i: (-u1_prob[i], u1_words[i]))
    old_to_new = [0] * n1
    for new_id, old_id in enumerate(order):
        old_to_new[old_id] = new_id

    words_s = [u1_words[old] for old in order]
    u1_prob_s = array.array('h', (u1_prob[old] for old in order))
    u1_bow_s = array.array('h', (u1_bow[old] for old in order))

    bos_raw = word_to_raw.get('<s>', word_to_raw.get('。'))
    eos_raw = word_to_raw.get('</s>', word_to_raw.get('。'))
    unk_raw = word_to_raw.get('<unk>')
    bos_id = old_to_new[bos_raw] if bos_raw is not None else 0xFFFFFFFF
    eos_id = old_to_new[eos_raw] if eos_raw is not None else 0xFFFFFFFF
    unk_id = old_to_new[unk_raw] if unk_raw is not None else 0xFFFFFFFF
    del word_to_raw, u1_words, u1_prob, u1_bow

    # Build CSR for bigrams (remapped to new IDs, sorted by w2)
    bg_off = array.array('I', [0] * (n1 + 1))
    bg_w2_bytes = bytearray()
    bg_prob_arr = array.array('h')
    # Map (w1_new, w2_new) -> bg_idx ONLY for bigrams that have bow != 0 or trigrams
    # First collect which (w1_new, w2_new) have trigrams
    tg_by_pair = {}
    for k in range(len(tg_w1)):
        k1 = old_to_new[tg_w1[k]]
        k2 = old_to_new[tg_w2[k]]
        k3 = old_to_new[tg_w3[k]]
        pair_key = (k1 << 20) | k2
        lst = tg_by_pair.get(pair_key)
        if lst is None:
            tg_by_pair[pair_key] = [(k3, tg_p[k])]
        else:
            lst.append((k3, tg_p[k]))
    del tg_w1, tg_w2, tg_w3, tg_p
    print(f'3-grams grouped into {len(tg_by_pair)} bigram heads ({time.time()-t0:.1f}s)', flush=True)

    t_bg_idx = array.array('I')
    t_bg_bow = array.array('h')
    tg_off = array.array('I', [0])
    tg_w3_bytes = bytearray()
    tg_prob_arr = array.array('h')

    bg_count = 0
    tg_count = 0
    for new_w1, old_w1 in enumerate(order):
        entries = bg_by_w1[old_w1]
        bg_by_w1[old_w1] = None
        if entries:
            remapped = [(old_to_new[i2], pq, bq) for (i2, pq, bq) in entries]
            remapped.sort(key=lambda x: x[0])
            for w2, pq, bq in remapped:
                bg_w2_bytes.append(w2 & 0xFF)
                bg_w2_bytes.append((w2 >> 8) & 0xFF)
                bg_w2_bytes.append((w2 >> 16) & 0xFF)
                bg_prob_arr.append(pq)
                pair_key = (new_w1 << 20) | w2
                tgs = tg_by_pair.pop(pair_key, None)
                if bq != 0 or tgs is not None:
                    t_bg_idx.append(bg_count)
                    t_bg_bow.append(bq)
                    if tgs is not None:
                        tgs.sort(key=lambda x: x[0])
                        for w3, tpq in tgs:
                            tg_w3_bytes.append(w3 & 0xFF)
                            tg_w3_bytes.append((w3 >> 8) & 0xFF)
                            tg_w3_bytes.append((w3 >> 16) & 0xFF)
                            tg_prob_arr.append(tpq)
                        tg_count += len(tgs)
                    tg_off.append(tg_count)
                bg_count += 1
        bg_off[new_w1 + 1] = bg_count

    n2 = bg_count
    n2_bow = len(t_bg_idx)
    n3 = tg_count
    print(f'CSR built: n1={n1}, n2={n2}, n2Bow={n2_bow}, n3={n3}, orphan_tg_heads={len(tg_by_pair)} ({time.time()-t0:.1f}s)', flush=True)

    vocab_bytes = ('\0'.join(words_s)).encode('utf8')
    vocab_len = len(vocab_bytes)

    # Compute 4-byte aligned section offsets
    off_vocab = 64
    off_u1 = align4(off_vocab + vocab_len)
    u1_prob_b = u1_prob_s.tobytes()
    u1_bow_b = u1_bow_s.tobytes()
    bg_off_b = bg_off.tobytes()
    u1_size = align4(len(u1_prob_b)) + align4(len(u1_bow_b)) + len(bg_off_b)

    off_bg = off_u1 + u1_size
    bg_prob_b = bg_prob_arr.tobytes()
    bg_size = align4(len(bg_w2_bytes)) + align4(len(bg_prob_b))

    off_tg_idx = off_bg + bg_size
    t_bg_idx_b = t_bg_idx.tobytes()
    t_bg_bow_b = t_bg_bow.tobytes()
    tg_off_b = tg_off.tobytes()
    tg_idx_size = len(t_bg_idx_b) + align4(len(t_bg_bow_b)) + len(tg_off_b)

    off_tg = off_tg_idx + tg_idx_size
    tg_prob_b = tg_prob_arr.tobytes()

    header = struct.pack(
        '<16I',
        0x4D4C5254,  # "TRLM"
        1,           # version
        n1,
        n2,
        n2_bow,
        n3,
        bos_id,
        eos_id,
        unk_id,
        vocab_len,
        off_vocab,
        off_u1,
        off_bg,
        off_tg_idx,
        off_tg,
        0,
    )

    def write_padded(f, b):
        f.write(b)
        rem = len(b) & 3
        if rem:
            f.write(b'\0' * (4 - rem))

    with open(out_path, 'wb') as f:
        f.write(header)
        assert f.tell() == off_vocab
        write_padded(f, vocab_bytes)
        assert f.tell() == off_u1
        write_padded(f, u1_prob_b)
        write_padded(f, u1_bow_b)
        f.write(bg_off_b)
        assert f.tell() == off_bg
        write_padded(f, bg_w2_bytes)
        write_padded(f, bg_prob_b)
        assert f.tell() == off_tg_idx
        f.write(t_bg_idx_b)
        write_padded(f, t_bg_bow_b)
        f.write(tg_off_b)
        assert f.tell() == off_tg
        write_padded(f, tg_w3_bytes)
        write_padded(f, tg_prob_b)
        total = f.tell()

    print(f'Wrote {out_path}: {total / 1024 / 1024:.2f} MB in {time.time()-t0:.1f}s')


if __name__ == '__main__':
    main()
