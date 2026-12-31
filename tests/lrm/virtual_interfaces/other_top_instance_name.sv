// The name of an instance under another top-level module is a value for a handle (25.9), as
// a hierarchical name can start at any top (23.6).
interface bus;
  int n = 0;
endinterface

module user #(
    parameter int T = 1
);
  virtual bus v;
  initial begin
    #T v = m_top.b;
    $display("equal %0d %0d", v == m_top.b, v == m_top.c);
    v.n += T;
    $display("value %0d", v.n);
  end
endmodule

module a_top;
  user #(1) u();
endmodule

module m_top;
  bus b();
  bus c();
endmodule

module z_top;
  user #(2) u();
endmodule
