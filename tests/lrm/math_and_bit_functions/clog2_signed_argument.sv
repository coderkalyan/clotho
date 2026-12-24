// 20.8.1: the argument is treated as unsigned, at its own width.
module top;
  int i;
  logic signed [3:0] s;
  initial begin
    i = -1;
    $display("int -1 %0d", $clog2(i));
    s = -8;
    $display("4-bit -8 %0d", $clog2(s));
    s = -1;
    $display("4-bit -1 %0d", $clog2(s));
  end
endmodule
