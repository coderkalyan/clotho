// An always_comb follows a module's own handle to an instance under another top-level module
// (9.2.2.2.1), and a continuous assignment evaluated again for its argument reads through it
// (10.3.2).
interface bus;
  int n = 0;
endinterface

package p;
  virtual bus v;
endpackage

module user #(
    parameter int T = 1
);
  virtual bus w;
  int k = 0;
  int c, y;

  function int get(int unused);
    return w == null ? -1 : w.n + 8;
  endfunction

  assign y = get(k);
  always_comb c = w == null ? -1 : w.n;

  initial begin
    #T $display("null %0d %0d", y, c);
    w = p::v;
    k = 1;
    #1 $display("set %0d %0d", y, c);
    p::v.n = T;
  end
endmodule

module a_top;
  user #(10) u();
endmodule

module m_top;
  bus b();
  initial p::v = b;
endmodule

module z_top;
  user #(20) u();
endmodule
