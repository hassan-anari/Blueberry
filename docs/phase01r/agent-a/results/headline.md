### Normalized WER by set (main variant per model; skelCER for HamBam)

| model | variant | fleurs_dev40 | fleurs_test | fleurs_core | cv_test400 | noise_cafe10 | noise_street10 | noise_cafe5 | noise_street5 | fleurs_long | hambam_long |
|---|---|---|---|---|---|---|---|---|---|---|---|
| tinyasr en-fa | t4b4 | 0.075 | 0.075 | 0.080 | 0.213 | 0.081 | 0.076 | 0.097 | 0.079 | 0.097 | skelCER 0.168 |
| Shenava v1.5 | t4b4 | 0.075 | 0.071 | 0.072 | 0.209 | 0.081 | 0.074 | 0.099 | 0.082 | 0.095 | skelCER 0.168 |
| Shenava v1.6 | t4b4 | 0.073 | 0.070 | 0.070 | 0.210 | 0.079 | 0.075 | 0.095 | 0.078 | 0.084 | skelCER 0.166 |
| Vosk small-fa | t1 | 0.113 | 0.125 | 0.128 | 0.282 | 0.160 | 0.143 | 0.232 | 0.167 | 0.148 | skelCER 0.216 |
| Whisper turbo q5_0 | t4b1 | 0.239 | NOT RUN | 0.216 | NOT RUN | NOT RUN | NOT RUN | NOT RUN | NOT RUN | NOT RUN | NOT RUN |

### Headline (FLEURS test 871 where run; Whisper: matched Phase 01A dev40 + core120 only)

| model | variant | set | files | WER norm | WER raw | CER | omission | insertion | num recall | RTF | cold load s | first result s | peak WS MB | peak priv MB | engine lib MB | word edits / audio min |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| tinyasr en-fa | t4b4 | fleurs_test | 871 | 0.075 | 0.160 | 0.019 | 0.011 | 0.020 | 0.909 | 0.0190 | 0.30 | 1.40 | 109 | 127 | 1.23 | 7.3 |
| tinyasr en-fa | t4b4 | fleurs_dev40 | 40 | 0.075 | 0.168 | 0.024 | 0.007 | 0.028 | 0.920 | 0.0193 | 0.30 | 0.67 | 99 | 127 | 1.23 | 7.3 |
| Shenava v1.5 | t4b4 | fleurs_test | 871 | 0.071 | 0.158 | 0.020 | 0.009 | 0.020 | 0.904 | 0.0189 | 0.16 | 0.68 | 106 | 106 | 1.23 | 6.8 |
| Shenava v1.5 | t4b4 | fleurs_dev40 | 40 | 0.075 | 0.168 | 0.027 | 0.007 | 0.031 | 0.920 | 0.0191 | 0.16 | 0.53 | 99 | 97 | 1.23 | 7.3 |
| Shenava v1.6 | t4b4 | fleurs_test | 871 | 0.070 | 0.163 | 0.022 | 0.009 | 0.020 | 0.892 | 0.0188 | 0.17 | 0.68 | 112 | 115 | 1.23 | 6.8 |
| Shenava v1.6 | t4b4 | fleurs_dev40 | 40 | 0.073 | 0.171 | 0.028 | 0.006 | 0.031 | 0.920 | 0.0192 | 0.16 | 0.53 | 98 | 96 | 1.23 | 7.1 |
| Vosk small-fa | t1 | fleurs_test | 871 | 0.125 | 0.289 | 0.047 | 0.013 | 0.036 | 0.827 | 0.0947 | 0.50 | 2.71 | 243 | 1023 | 0.09 | 12.1 |
| Vosk small-fa | t1 | fleurs_dev40 | 40 | 0.113 | 0.275 | 0.052 | 0.007 | 0.043 | 0.840 | 0.0934 | 0.51 | 1.99 | 237 | 883 | 0.09 | 11.0 |
| Whisper turbo q5_0 | t4b1 | fleurs_dev40 | 40 | 0.239 | 0.398 | 0.068 | 0.026 | 0.035 | 0.800 | 1.9843 | 0.17 | 31.32 | 759 | 1259 | 5.33 | 23.1 |
| Whisper turbo q5_0 | t4b1 | fleurs_core | 120 | 0.216 | 0.364 | 0.076 | 0.027 | 0.033 | 0.753 | 1.9992 | 0.18 | 30.57 | 787 | 1321 | 5.33 | 20.8 |

### Thread scaling and decoding (fleurs_core 120 clips)

| model | variant | WER | CER | RTF | load s | peak WS MB |
|---|---|---|---|---|---|---|
| tinyasr en-fa | t1b4 | 0.080 | 0.026 | 0.0313 | 0.30 | 100 |
| tinyasr en-fa | t2b4 | 0.080 | 0.026 | 0.0196 | 0.30 | 104 |
| tinyasr en-fa | t4b4 | 0.080 | 0.026 | 0.0186 | 0.30 | 105 |
| tinyasr en-fa | t4b1 | 0.080 | 0.026 | 0.0157 | 0.30 | 114 |
| Shenava v1.5 | t1b4 | 0.072 | 0.026 | 0.0309 | 0.17 | 100 |
| Shenava v1.5 | t2b4 | 0.072 | 0.026 | 0.0192 | 0.16 | 104 |
| Shenava v1.5 | t4b4 | 0.072 | 0.026 | 0.0184 | 0.16 | 105 |
| Shenava v1.5 | t4b1 | 0.075 | 0.027 | 0.0155 | 0.16 | 108 |
| Shenava v1.6 | t1b4 | 0.070 | 0.029 | 0.0307 | 0.16 | 100 |
| Shenava v1.6 | t2b4 | 0.070 | 0.029 | 0.0191 | 0.16 | 103 |
| Shenava v1.6 | t4b4 | 0.070 | 0.029 | 0.0182 | 0.16 | 105 |
| Shenava v1.6 | t4b1 | 0.076 | 0.029 | 0.0153 | 0.16 | 111 |
| Vosk small-fa | t1 | 0.128 | 0.053 | 0.0873 | 0.49 | 251 |
| Whisper turbo q5_0 | t4b1 | 0.216 | 0.076 | 1.9992 | 0.18 | 787 |

### Greedy vs beam (tinyasr family, t4)

| model | set | WER beam4 | WER greedy | RTF beam4 | RTF greedy |
|---|---|---|---|---|---|
| tinyasr en-fa | fleurs_dev40 | 0.075 | 0.076 | 0.0193 | 0.0165 |
| tinyasr en-fa | fleurs_test | 0.075 | 0.077 | 0.0190 | 0.0161 |
| tinyasr en-fa | fleurs_core | 0.080 | 0.080 | 0.0186 | 0.0157 |
| tinyasr en-fa | cv_test400 | 0.213 | 0.210 | 0.0215 | 0.0184 |
| tinyasr en-fa | noise_cafe10 | 0.081 | 0.082 | 0.0193 | 0.0165 |
| tinyasr en-fa | noise_street10 | 0.076 | 0.077 | 0.0183 | 0.0155 |
| tinyasr en-fa | noise_cafe5 | 0.097 | 0.099 | 0.0201 | 0.0172 |
| tinyasr en-fa | noise_street5 | 0.079 | 0.082 | 0.0182 | 0.0155 |
| tinyasr en-fa | fleurs_long | 0.097 | 0.095 | 0.0138 | 0.0110 |
| tinyasr en-fa | hambam_long | skelCER 0.168 | skelCER 0.168 | 0.0189 | 0.0185 |
| Shenava v1.5 | fleurs_dev40 | 0.075 | 0.077 | 0.0191 | 0.0165 |
| Shenava v1.5 | fleurs_test | 0.071 | 0.073 | 0.0189 | 0.0161 |
| Shenava v1.5 | fleurs_core | 0.072 | 0.075 | 0.0184 | 0.0155 |
| Shenava v1.5 | cv_test400 | 0.209 | 0.208 | 0.0213 | 0.0185 |
| Shenava v1.5 | noise_cafe10 | 0.081 | 0.082 | 0.0194 | 0.0163 |
| Shenava v1.5 | noise_street10 | 0.074 | 0.075 | 0.0182 | 0.0153 |
| Shenava v1.5 | noise_cafe5 | 0.099 | 0.101 | 0.0205 | 0.0174 |
| Shenava v1.5 | noise_street5 | 0.082 | 0.083 | 0.0179 | 0.0152 |
| Shenava v1.5 | fleurs_long | 0.095 | 0.091 | 0.0137 | 0.0109 |
| Shenava v1.5 | hambam_long | skelCER 0.168 | skelCER 0.165 | 0.0180 | 0.0162 |
| Shenava v1.6 | fleurs_dev40 | 0.073 | 0.081 | 0.0192 | 0.0164 |
| Shenava v1.6 | fleurs_test | 0.070 | 0.072 | 0.0188 | 0.0158 |
| Shenava v1.6 | fleurs_core | 0.070 | 0.076 | 0.0182 | 0.0153 |
| Shenava v1.6 | cv_test400 | 0.210 | 0.214 | 0.0219 | 0.0185 |
| Shenava v1.6 | noise_cafe10 | 0.079 | 0.085 | 0.0191 | 0.0191 |
| Shenava v1.6 | noise_street10 | 0.075 | 0.077 | 0.0181 | 0.0154 |
| Shenava v1.6 | noise_cafe5 | 0.095 | 0.103 | 0.0244 | 0.0170 |
| Shenava v1.6 | noise_street5 | 0.078 | 0.081 | 0.0183 | 0.0154 |
| Shenava v1.6 | fleurs_long | 0.084 | 0.088 | 0.0136 | 0.0109 |
| Shenava v1.6 | hambam_long | skelCER 0.166 | skelCER 0.166 | 0.0176 | 0.0162 |

### Word timing vs MMS-FA forced alignment (fleurs_core, machine reference)

| model | variant | word_ts | matched words | onset median/p90 ms | onset <=100/<=200 ms | offset median/p90 ms | signed onset bias ms | bias-removed onset median/p90 ms (in-sample) | bias-removed <=100/<=200 | sanity issues |
|---|---|---|---|---|---|---|---|---|---|---|
| tinyasr en-fa | t1b4 | native | 2870 | 72/232 | 0.62/0.86 | 76/210 | 48.0 | 61/206 | 0.70/0.89 | 0 |
| tinyasr en-fa | t2b4 | native | 2870 | 72/232 | 0.62/0.86 | 76/210 | 48.0 | 61/206 | 0.70/0.89 | 0 |
| tinyasr en-fa | t4b1 | native | 2864 | 72/233 | 0.62/0.86 | 74/207 | 50.0 | 61/207 | 0.70/0.89 | 0 |
| tinyasr en-fa | t4b4 | native | 2870 | 72/232 | 0.62/0.86 | 76/210 | 48.0 | 61/206 | 0.70/0.89 | 0 |
| Shenava v1.5 | t1b4 | native | 2887 | 72/235 | 0.63/0.86 | 77/212 | 47.0 | 62/216 | 0.69/0.88 | 0 |
| Shenava v1.5 | t2b4 | native | 2887 | 72/235 | 0.63/0.86 | 77/212 | 47.0 | 62/216 | 0.69/0.88 | 0 |
| Shenava v1.5 | t4b1 | native | 2879 | 72/243 | 0.62/0.86 | 76/210 | 49.0 | 61/218 | 0.69/0.88 | 0 |
| Shenava v1.5 | t4b4 | native | 2887 | 72/235 | 0.63/0.86 | 77/212 | 47.0 | 62/216 | 0.69/0.88 | 0 |
| Shenava v1.6 | t1b4 | native | 2890 | 72/243 | 0.63/0.86 | 82/211 | 45.0 | 62/216 | 0.69/0.88 | 0 |
| Shenava v1.6 | t2b4 | native | 2890 | 72/243 | 0.63/0.86 | 82/211 | 45.0 | 62/216 | 0.69/0.88 | 0 |
| Shenava v1.6 | t4b1 | native | 2878 | 72/245 | 0.62/0.85 | 77/210 | 49.0 | 62/218 | 0.69/0.88 | 0 |
| Shenava v1.6 | t4b4 | native | 2890 | 72/243 | 0.63/0.86 | 82/211 | 45.0 | 62/216 | 0.69/0.88 | 0 |
| Vosk small-fa | t1 | native | 2769 | 42/114 | 0.88/0.95 | 51/152 | -42.0 | 19/73 | 0.93/0.95 | 0 |
| Whisper turbo q5_0 | t4b1 | token | 2492 | 354/1243 | 0.19/0.33 | 214/956 | -327.5 | 246/986 | 0.19/0.39 | 37 |

### Text details on FLEURS test 871 (main variant; Whisper: fleurs_core 120)

| model | set | punct P | punct R | ref ZWNJ words written with ZWNJ | number-token recall | Latin-word recall (n) | WER on clips with digits/Latin (n clips) | clips with >=4 inserted words in a row | empty outputs |
|---|---|---|---|---|---|---|---|---|---|
| tinyasr en-fa | fleurs_test | 0.920 | 0.752 | 0.82 (1170/1421) | 0.909 | 0.192 (26) | 0.093 (181) | 7 | 0 |
| Shenava v1.5 | fleurs_test | 0.901 | 0.755 | 0.83 (1183/1421) | 0.904 | 0.154 (26) | 0.089 (181) | 7 | 0 |
| Shenava v1.6 | fleurs_test | 0.884 | 0.698 | 0.83 (1175/1421) | 0.892 | 0.115 (26) | 0.092 (181) | 9 | 0 |
| Vosk small-fa | fleurs_test | - | 0.000 | 0.77 (1090/1421) | 0.827 | 0.000 (26) | 0.165 (181) | 15 | 0 |
| Whisper turbo q5_0 | fleurs_core | 0.917 | 0.362 | 0.00 (0/198) | 0.753 | 0.000 (10) | 0.259 (30) | 2 | 0 |

### Utterance boundaries vs HUMAN annotation (HamBam colloquial, 6 recordings)

| model | variant | utterances | without words | onset median/p90 ms | onset <=200 ms | offset median/p90 ms | offset <=200 ms | signed onset/offset median ms |
|---|---|---|---|---|---|---|---|---|
| tinyasr en-fa | t4b1 | 212 | 3 | 160/867 | 0.56 | 137/367 | 0.67 | 160.0/-133.0 |
| tinyasr en-fa | t4b4 | 212 | 3 | 150/835 | 0.56 | 136/367 | 0.66 | 150.0/-133.0 |
| Shenava v1.5 | t4b1 | 212 | 3 | 163/835 | 0.56 | 133/352 | 0.69 | 160.0/-128.0 |
| Shenava v1.5 | t4b4 | 212 | 3 | 150/835 | 0.57 | 140/367 | 0.68 | 144.0/-136.0 |
| Shenava v1.6 | t4b1 | 212 | 3 | 162/826 | 0.55 | 137/367 | 0.69 | 160.0/-132.0 |
| Shenava v1.6 | t4b4 | 212 | 3 | 158/786 | 0.56 | 137/362 | 0.67 | 150.0/-133.0 |
| Vosk small-fa | t1 | 212 | 3 | 101/700 | 0.60 | 60/296 | 0.79 | 68.0/-26.0 |
