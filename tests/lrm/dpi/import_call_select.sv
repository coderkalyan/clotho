// 13.4.1: the result of an import can be selected from like an implicit variable.
module t;
  import "DPI-C" function int abs(input int a);
  initial $display("bits %b", abs(-44)[5:2]);
endmodule
