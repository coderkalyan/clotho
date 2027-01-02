// 10.6.1: `deassign` ends a procedural `assign`. With none active it does nothing, and
// a continuously driven variable keeps following its driver.
module top;
  logic u, v, a = 1'b1;
  assign u = a;
  assign #5 v = a;
  initial begin
    #10 deassign u;
    deassign v;
    #1  $display("%b %b", u, v);
    a = 1'b0;
    #10 $display("%b %b", u, v);
    // Never executed: makes u and v variables that the design can force.
    if (a === 1'bx) force {u, v} = 2'b11;
  end
endmodule
