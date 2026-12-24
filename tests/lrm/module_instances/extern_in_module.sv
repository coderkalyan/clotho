// 23.5: an extern declaration can appear inside a module.
module top;
  extern module inner(input logic [7:0] a);
  module inner(.*);
    initial #1 $display("a=%h", a);
  endmodule
  inner u(8'h11);
endmodule
