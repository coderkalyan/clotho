// A delayed and an undelayed assignment drive different parts of one variable.
// Forcing the variable overrides both, and releasing it reestablishes both.
module top;
  logic [3:0] hi, lo;
  logic [7:0] v;
  assign #5 v[3:0] = lo;
  assign    v[7:4] = hi;
  initial begin
    hi = 4'h2;
    lo = 4'h1;
    #10 force v = 8'hff;
    #10 hi = 4'h4;
    #1  lo = 4'h3;
    #14 $display("forced v=%h", v);
    #5  release v;
    #10 $display("released v=%h", v);
    $finish;
  end
endmodule
