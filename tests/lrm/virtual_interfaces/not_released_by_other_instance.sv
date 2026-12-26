// 25.9, 9.4.5, 15.5.1: a write through a handle releases nothing that waits for the same variable
// of an instance the handle does not name.
interface bus;
  logic a = 0, b = 0, c = 0;
  string s = "";
  int m [2];
  struct { int p; int q; } r;
endinterface

module top;
  bus i0 ();
  bus i1 ();
  virtual bus v = i1;
  event e;
  int x = 0, y = 0, z = 0, n = 0, k = 0, l = 0;

  always @(e) n++;

  initial begin
    i1.m[0] = 3;
    x <= @(posedge i0.a) 1;
    ->> @(posedge i0.b) e;
    y <= @(posedge i0.c) 1;
    z <= @(i0.s) 1;
    k <= @(i0.m[1]) 1;
    l <= @(i0.r.p) 1;
    #1 v.a = 1;
    v.b = 1;
    v.c <= 1;
    v.s = "b";
    v.m[1] <= 5;
    v.r.p = 5;
    #1 $display("other instance %0d %0d %0d %0d %0d %0d", x, n, y, z, k, l);
    v = i0;
    v.a = 1;
    v.b = 1;
    v.c <= 1;
    v.s = "b";
    v.m[1] <= 5;
    v.r.p = 5;
    #1 $display("its own %0d %0d %0d %0d %0d %0d", x, n, y, z, k, l);
  end
endmodule
