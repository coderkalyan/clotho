// 25.9, 9.4.5, 15.5.1: a write through a handle is a change of the variable of the instance the
// handle names. It releases what waits for that variable, though nothing waits for the same
// variable of the other instance, and a write by name to one of the two makes no difference.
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
    x <= @(posedge i1.a) 1;
    ->> @(posedge i1.b) e;
    y <= @(posedge i1.c) 1;
    z <= @(i1.s) 1;
    k <= @(i1.m[1]) 1;
    l <= @(i1.r.p) 1;
    #1 v.a = 1;
    v.b = 1;
    v.c <= 1;
    v.s = "b";
    v.m[1] <= 5;
    v.r.p = 5;
    #1 $display("blocking %0d event %0d nonblocking %0d string %0d element %0d member %0d", x, n, y, z, k, l);
  end
endmodule
