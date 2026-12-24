// 23.3.3, 28.12.1: strengths pass through an inout port, so a pull driver inside
// overrides a weak one outside, and the weak one shows once the other is off.
module child(inout wire p, input var logic i);
  assign (pull1, pull0) p = i;
endmodule

module top;
  logic i = 1'b0;
  wire w;
  assign (weak1, weak0) w = 1'b1;
  child c(w, i);

  initial begin
    #1 $display("conflict %v %v", w, c.p);
    i = 1'bz;
    #1 $display("inside off %v %v", w, c.p);
  end
endmodule
