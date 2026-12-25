// 35.5.2: a function with an inout argument cannot be pure.
module t;
  import "DPI-C" pure function int imp_a(input int a, inout int b);
  initial $display("illegal");
endmodule
