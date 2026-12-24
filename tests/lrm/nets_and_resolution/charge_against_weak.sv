// Table 28-7: a large charge is stronger than a weak drive, a medium one is not.
module top;
  logic d;
  trireg (large) l;
  trireg (medium) m;
  wire a, b;
  assign l = d;
  assign m = d;
  nmos n1 (a, l, 1'b1);
  nmos n2 (b, m, 1'b1);
  assign (weak1, weak0) a = 1'b0;
  assign (weak1, weak0) b = 1'b0;
  initial begin
    d = 1'b1;
    #1 d = 1'bz;
    #1 $display("%v %v", a, b);
  end
endmodule
