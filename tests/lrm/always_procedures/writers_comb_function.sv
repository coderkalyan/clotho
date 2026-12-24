// 9.2.2.2: a variable assigned within a function that always_comb calls counts
// as assigned by the always_comb.
module top;
  int a;
  int y; function void f(); y = a; endfunction always_comb f(); initial y = 1;
endmodule
