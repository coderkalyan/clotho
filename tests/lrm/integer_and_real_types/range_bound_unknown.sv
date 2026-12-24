// 6.9.1: a bound shall not contain x or z bits.
module top;
  logic [2'b1x:0] v;
  initial $display("not reached");
endmodule
