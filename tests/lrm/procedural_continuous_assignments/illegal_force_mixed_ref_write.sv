// 10.6.2, 23.3.3.2: the procedural assignment is made through a ref port.
module child(ref logic [1:0] r);
  initial r[1] = 1'b1;
endmodule

module top;
  logic a = 1'b0;
  logic [1:0] v;
  assign v[0] = a;
  child u(.r(v));
  initial begin
    force v = 2'b01; // illegal
  end
endmodule
