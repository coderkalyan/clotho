// 3.12.1: the compilation-unit scope is not used in an import declaration.
int v = 1;

module top;
  import $unit::v;
  initial $display("done");
endmodule
