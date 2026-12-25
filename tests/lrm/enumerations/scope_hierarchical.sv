// 23.6: a member declared in a module may be read through the path of each instance.
module sub #(parameter int P = 1);
  enum {IDLE = P, BUSY} st;
endmodule

module top;
  sub #(.P(3))  u1();
  sub #(.P(10)) u2();
  initial $display("%0d %0d", u1.BUSY, u2.BUSY);
endmodule
