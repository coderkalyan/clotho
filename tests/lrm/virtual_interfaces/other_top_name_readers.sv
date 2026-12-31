// A write through a handle in one top-level module changes the variable of the instance, so
// whatever reads it by the instance's name in another top follows (25.9, 9.2.2.2.1, 9.4.2,
// 10.3.2).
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
  int y, c;
  int runs = 0;
  assign y = b.n;
  always_comb c = b.n;
  always @(b.n) runs++;
  initial begin
    p::v = b;
    #11 $display("%0d %0d %0d", y, c, runs);
    #10 $display("%0d %0d %0d", y, c, runs);
  end
endmodule

module z_top;
  user #(20) u();
endmodule
