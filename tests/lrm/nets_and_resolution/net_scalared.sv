// 6.7, 6.9.2: scalared is allowed on a net with a packed dimension, and permits selects.
module top;
  wire scalared [3:0] v;
  assign v[0] = 1'b1;
  assign v[3:1] = 3'b010;
  initial #1 $display("%b %b", v, v[2]);
endmodule
