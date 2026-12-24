// A member is a net_lvalue, so a constant cannot tie a bit off.
module top;
  wire [1:0] bus;
  wire a;
  alias bus = {a, 1'b0};
endmodule
