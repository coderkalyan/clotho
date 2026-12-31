// A handle can hold an instance under any top-level module (25.9). The same code uses it
// from a top on each side of the instance's.
interface bus #(
    parameter int W = 8
);
  logic [W-1:0] x = 1;
  int a[2] = '{2, 3};
  if (1) begin : g
    int n = 4;
  end
  modport m(ref x);
endinterface

package p;
  virtual bus v;
  virtual bus.m vm;
  virtual bus #(16) wide;
  virtual bus arr[2];
endpackage

module user #(
    parameter int T = 1
);
  initial begin
    #T $display("read %0d %0d %0d", p::v.x, p::v.a[1], p::v.g.n);
    $display("others %0d %0d %0d", p::vm.x, p::wide.x, p::arr[1].x);
    p::v.x = 8'(T + 1);
    p::v.a[1] <= T + 2;
    p::v.g.n = T + 3;
    p::vm.x = 8'(T + 4);
    p::wide.x = 16'(T + 300);
    fork
      p::arr[1].x = 8'(T + 5);
    join
    assert (p::v.x == 8'(T + 1))
    else $display("assert fails");
  end
endmodule

module holder;
  bus b();
  bus c();
  bus #(16) w();
endmodule

module a_top;
  user #(10) u();
endmodule

module m_top;
  holder h();
  bus s[2]();
  initial begin
    p::v = h.b;
    p::vm = h.c;
    p::wide = h.w;
    p::arr[0] = s[0];
    p::arr[1] = s[1];
    #15 $display("written %0d %0d %0d", h.b.x, h.b.a[1], h.b.g.n);
    $display("others %0d %0d %0d %0d", h.c.x, h.w.x, s[0].x, s[1].x);
    #10 $display("written %0d %0d %0d", h.b.x, h.b.a[1], h.b.g.n);
    $display("others %0d %0d %0d %0d", h.c.x, h.w.x, s[0].x, s[1].x);
  end
endmodule

module z_top;
  user #(20) u();
endmodule
