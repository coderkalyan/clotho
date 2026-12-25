// 10.9.2, 7.2.1: a pattern for a packed structure sets members, each at its own width.
module top;
  struct packed { logic [3:0] a; logic [7:0] b; } p;
  initial begin
    p = '{1, 2};
    $display("%h", p);
    p = '{b:3, a:4};
    $display("%h", p);
  end
endmodule
