// 6.6.4, 28.15.2: with its driver off, a trireg keeps the last driven value at its charge
// strength, medium when none is given.
module top;
  logic d;
  trireg (small) s;
  trireg n;
  trireg (large) l;
  assign s = d;
  assign n = d;
  assign l = d;
  initial begin
    d = 1'b1;
    #1 $display("%v %v %v", s, n, l);
    d = 1'bz;
    #1 $display("%v %v %v", s, n, l);
    d = 1'b0;
    #1 $display("%v %v %v", s, n, l);
    d = 1'bz;
    #1 $display("%v %v %v", s, n, l);
  end
endmodule
