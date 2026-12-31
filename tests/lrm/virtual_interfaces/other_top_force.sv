// A force of a variable overrides a write through a handle from another top-level module,
// and a released variable keeps its value until the next write (10.6.2, 25.9).
interface bus;
  int n = 0;
endinterface

package p;
  virtual bus v;
endpackage

module user #(
    parameter int T = 1
);
  initial #T p::v.n = T;
endmodule

module a_top;
  user #(10) u();
endmodule

module m_top;
  bus b();
  initial begin
    p::v = b;
    #5 force b.n = 9;
    #7 $display("forced %0d", b.n);
    #3 release b.n;
    #1 $display("released %0d", b.n);
    #5 $display("written %0d", b.n);
  end
endmodule

module z_top;
  user #(20) u();
endmodule
