// 23.3.3, 4.9.6: an inout port reduces no strength, unlike a tran, which would
// turn supply into strong (28.13) and leave a conflict with the driver outside.
module child(inout wire p);
  assign (supply1, supply0) p = 1'b1;
endmodule

module top;
  wire w;
  assign w = 1'b0;
  child c(w);

  initial #1 $display("%v %v", w, c.p);
endmodule
