// 6.6.4: in the driven state value and strength are the driver's, even when the charge held
// before was stronger: large is above weak in Table 28-7.
module top;
  logic d;
  trireg (large) t;
  assign (weak1, weak0) t = d;
  initial begin
    d = 1'b1;
    #1 $display("%v", t);
    d = 1'bz;
    #1 $display("%v", t);
    d = 1'b0;
    #1 $display("%v", t);
    d = 1'bz;
    #1 $display("%v", t);
  end
endmodule
