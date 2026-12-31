// The size of a slice shall be constant (7.4.5). Only a queue slice can have variable bounds on
// both sides of the colon (7.10.1), and d is a dynamic array.
module t;
  class C;
    rand int n;
    int d[] = '{1, 2, 4, 8};
    int hi = 2;
    constraint c { n == d[0:hi].sum(); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.n);
  end
endmodule
