// 23.5, 23.4: an extern declaration inside a module describes the nested module of its name
// if there is one, not an outermost module with other ports.
module top;
  extern module sub(input logic [3:0] b);
  module sub(input logic [3:0] b);
    initial #1 $display("nested: b=%h", b);
  endmodule
  sub u(4'h5);
endmodule

module other;
  sub v(8'h11);
endmodule

module sub(input logic [7:0] a);
  initial #2 $display("outermost: a=%h", a);
endmodule
