// 8.5: a parameter reached through an instance is not a constant expression.
class Vector #(parameter int WIDTH = 7);
  int x;
endclass

module top;
  Vector #(3) v = new;
  localparam int W = v.WIDTH;
endmodule
