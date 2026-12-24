// The strength and the delay, in that order, apply to every assignment of the list.
module top;
  logic a, b;
  wire p, q;
  assign (pull1, weak0) #4 p = a, q = b;
  wire (pull1, weak0) #4 r = a, s = b;
  initial begin
    a = 1; b = 0;
    #20 $display("20 p=%v q=%v r=%v s=%v", p, q, r, s);
    a = 0; b = 1;
    #3 $display("23 p=%v q=%v r=%v s=%v", p, q, r, s);
    #2 $display("25 p=%v q=%v r=%v s=%v", p, q, r, s);
  end
endmodule
