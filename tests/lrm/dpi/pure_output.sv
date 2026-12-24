// 35.5.2: a function with an output argument cannot be pure.
module t;
  import "DPI-C" pure function int imp_a(input int a, output int b);
  initial $display("illegal");
endmodule
