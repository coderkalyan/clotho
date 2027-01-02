// 10.6.2: the ban is on the design, whether or not the statement executes.
module top;
  logic a = 1'b0;
  logic [1:0] v;
  assign v[0] = a;
  initial v[1] = 1'b1;
  initial if (0) release v; // illegal
endmodule
