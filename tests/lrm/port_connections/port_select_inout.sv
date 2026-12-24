// 23.2.2.1, 23.3.3, 6.6.1: an inout port that is a part-select of a net joins only
// those bits to the net outside. Drivers on both sides resolve on both, and the
// other bits stay z.
module child(a[1:0]);
  inout [3:0] a;
  assign a[1:0] = 2'bz1;
endmodule

module top;
  wire [1:0] w;
  assign w = 2'b1z;
  child c(w);

  initial begin
    #1 $display("inside %b", c.a);
    $display("outside %b", w);
  end
endmodule
