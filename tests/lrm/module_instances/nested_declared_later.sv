// 23.3.2, 23.4: a nested module can be declared after its instantiation.
module top;
  inner i(8'h11);
  module inner(input logic [7:0] a);
    initial #1 $display("a=%h", a);
  endmodule
endmodule
