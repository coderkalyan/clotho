// 6.5: a force is neither a continuous nor a procedural assignment, so it may be applied to
// a variable that has a continuous assignment.
module top;
  logic a, v;
  assign v = a;
  initial begin
    a = 1'b0;
    #1 $display("%b", v);
    force v = 1'b1;
    #1 $display("%b", v);
    release v;
    #1 $display("%b", v);
  end
endmodule
