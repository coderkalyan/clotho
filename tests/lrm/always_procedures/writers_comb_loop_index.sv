// 9.2.2.2, 11.5.3: a loop variable is not a constant expression. The longest
// static prefix of m[j] is m, though the loop never reaches m[3].
module top;
  int a, b;
  int m [4]; always_comb for (int j = 0; j < 2; j++) m[j] = a; always_comb m[3] = b;
endmodule
