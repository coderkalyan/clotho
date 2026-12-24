// 23.5: an extern declaration inside a module can describe an outermost module.
module top;
  extern module sub(input logic [7:0] a);
  sub u(8'h11);
endmodule

module sub(input logic [7:0] a);
  initial #1 $display("a=%h", a);
endmodule
