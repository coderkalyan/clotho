// 25.4: an interface output written by a connected module drives the external net.
interface src(output logic [3:0] q);
endinterface

module m(src p);
  initial #1 p.q = 4'h9;
endmodule

module top;
  wire [3:0] w;
  src i(.q(w));
  m u(.p(i));
  initial #2 $display("%h", w);
endmodule
