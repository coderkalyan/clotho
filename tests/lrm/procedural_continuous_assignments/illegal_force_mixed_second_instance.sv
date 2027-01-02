// 10.6.2: a force by hierarchical name into the second of two identical instances.
module child;
  logic a = 1'b0;
  logic [1:0] v;
  assign v[0] = a;
  initial v[1] = 1'b1;
endmodule

module top;
  child u1();
  child u2();
  initial begin
    force u2.v = 2'b01; // illegal
  end
endmodule
