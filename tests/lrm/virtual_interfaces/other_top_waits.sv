// A wait on a member wakes for the instance the handle holds, though a
// top-level module on either side of the waiting one declares it (25.9, 9.4.2, 9.4.3).
interface bus;
  int n = 0;
  int k = 0;
  bit c = 0;
  event e;
endinterface

package p;
  virtual bus v;
endpackage

module user #(
    parameter int T = 1
);
  int seen;

  initial #T @(p::v.e) $display("%0d event", $time);
  initial #(T + 1) @(p::v.n) $display("%0d change %0d", $time, p::v.n);
  initial #(T + 2) wait (p::v.n == 9) $display("%0d level %0d", $time, p::v.n);
  initial begin
    #(T + 3);
    @* seen = p::v.k;
    $display("%0d star %0d", $time, seen);
  end
  initial #(T + 4) @(posedge p::v.c) $display("%0d edge", $time);
  initial begin
    #(T + 4) @(p::v.k or negedge p::v.c);
    #30 $display("%0d list", $time);
  end
  initial begin
    #(T + 4) ->p::v.e;
  end
endmodule

module a_top;
  user #(10) u();
endmodule

module m_top;
  bus b();
  initial begin
    p::v = b;
    @(b.e);
    #1 $display("%0d triggered", $time);
    #1 b.n = 5;
    #1 b.n = 9;
    #1 b.k = 7;
    #1 b.c = 1;
    #10 b.n = 0;
    b.c = 0;
    @(b.e);
    #1 $display("%0d triggered", $time);
    #1 b.n = 6;
    #1 b.n = 9;
    #1 b.c = 1;
    #1 b.k = 8;
  end
endmodule

module z_top;
  user #(110) u();
endmodule
