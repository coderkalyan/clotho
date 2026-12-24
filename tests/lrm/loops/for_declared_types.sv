// 12.7: a name without a type shares the preceding type; a new type can follow.
module t;
  initial
    for (byte b = 127, c = b, int n = 300; b != -127; b++, c++, n++)
      $display("%0d %0d %0d", b, c, n);
endmodule
