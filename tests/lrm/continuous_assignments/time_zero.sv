// A continuous assignment is evaluated at time zero even if no operand ever changes.
module top;
  bit never;
  logic [3:0] v;
  logic nv;
  wire [3:0] w;
  assign v = 4'd5;
  assign w = 4'd9;
  assign nv = ~never;
  initial #1 $display("v=%0d w=%0d nv=%b", v, w, nv);
endmodule
