// 12.7.3: for a fixed-size array the loop variable is an int in expressions,
// signed and 32 bits wide however small the array is.
module t;
  int a [2];

  initial
    foreach (a[i]) $display("%0d %0d", i - 1, $bits(i));
endmodule
