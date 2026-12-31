// The instance a handle holds can be in a generate block, in an array of modules or in
// another interface, under another top-level module (25.9).
interface bus #(
    parameter int I = 0
);
  int n = I;
endinterface

interface box;
  bus #(9) in();
endinterface

package p;
  virtual bus #(5) v;
  virtual bus #(7) w;
  virtual bus #(9) z;
endpackage

module user #(
    parameter int T = 1
);
  initial begin
    #T $display("%0d %0d %0d", p::v.n, p::w.n, p::z.n);
    p::v.n = T;
    p::w.n = T + 1;
    p::z.n = T + 2;
  end
endmodule

module holder;
  bus #(7) b();
endmodule

module a_top;
  user #(10) u();
endmodule

module m_top;
  for (genvar i = 4; i < 6; i++) begin : g
    bus #(i) b();
  end
  holder h[2]();
  box x();
  initial begin
    p::v = g[5].b;
    p::w = h[1].b;
    p::z = x.in;
    #30 $display("%0d %0d %0d", g[5].b.n, h[1].b.n, x.in.n);
    $display("%0d %0d", g[4].b.n, h[0].b.n);
  end
endmodule

module z_top;
  user #(20) u();
endmodule
