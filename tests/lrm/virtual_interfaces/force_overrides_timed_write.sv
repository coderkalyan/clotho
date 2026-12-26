// LRM 10.6.2, 25.9, 9.4.5: a delayed update through a handle is overridden if the variable of the
// instance that the handle referred to when the statement executed is forced.
interface ifc;
  logic [7:0] a = 0, b = 0;
endinterface

module top;
  ifc i0(), i1();
  virtual ifc v;
  event e;

  initial begin
    v = i1;
    force i1.a = 9;
    v.a <= #1 2;
    v.b <= #1 3;
    v.a <= @(e) 6;
    v.b <= @(e) 7;
    i0.a <= #1 4;
    v = i0;
    v.a[7] <= @(e) 1;
    #2 $display("%0d %0d %0d", i0.a, i1.a, i1.b);
    -> e;
    #1 $display("%0d %0d %0d", i0.a, i1.a, i1.b);
    release i1.a;
    v = i1;
    v.a <= #1 5;
    #2 $display("%0d %0d", i0.a, i1.a);
  end
endmodule
