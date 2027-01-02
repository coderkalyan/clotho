// 10.6.2, 23.3.3.2: a ref port is the variable connected to it.
module child(ref logic [1:0] r);
  initial begin
    force r = 2'b01; // illegal
  end
endmodule

module top;
  logic a = 1'b0;
  logic [1:0] v;
  assign v[0] = a;
  initial v[1] = 1'b1;
  child u(.r(v));
endmodule
