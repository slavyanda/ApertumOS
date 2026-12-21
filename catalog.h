static const struct {
  char *id, *url;
  U len;
  B hash[32];
} catalog[] = {
    {"counter",
     "https://raw.githubusercontent.com/slavyanda/ApertumOS/"
     "a688a169ef970f1dafbe2fc80d21aa4879c96007/dist/counter.ospkg",
     455,
     {69,  138, 81,  150, 145, 159, 90,  139, 143, 60,  170,
      11,  136, 204, 83,  123, 168, 68,  192, 249, 151, 228,
      101, 49,  156, 90,  233, 220, 138, 218, 162, 150}},
    {"dice",
     "https://raw.githubusercontent.com/slavyanda/ApertumOS/"
     "a688a169ef970f1dafbe2fc80d21aa4879c96007/dist/dice.ospkg",
     440,
     {6,   120, 170, 129, 45,  14, 177, 129, 159, 230, 185,
      197, 199, 247, 208, 217, 39, 210, 155, 95,  100, 179,
      62,  4,   146, 175, 52,  84, 229, 201, 245, 248}},
};
