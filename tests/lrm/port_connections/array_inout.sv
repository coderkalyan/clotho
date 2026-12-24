// 23.3.3.3, 23.3.3.5: an inout array of nets joins each element to its
// counterpart, left to left, and each pair conducts both ways.
module child(inout wire p[0:1]);
  assign p[0] = 1'b1;
endmodule

module top;
  wire w[1:0];
  assign w[0] = 1'b0;
  child c(w);

  initial begin
    #1 $display("outside %b %b", w[1], w[0]);
    $display("inside %b %b", c.p[0], c.p[1]);
  end
endmodule
