// 35.5.2: a void function cannot be pure.
module t;
  import "DPI-C" pure function void imp_a(input int a);
  initial $display("illegal");
endmodule
