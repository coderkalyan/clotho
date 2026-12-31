// An x in a state element that the slice selects is an error (18.3). The call returns 0 and
// leaves n as it was (18.6.3). The slice that does not select it is valid.
module t;
  class C;
    rand int n;
    logic [3:0] q[$] = {4'd1, 4'bxxxx, 4'd2, 4'd3};
    int lo, hi;
    constraint c { n == q[lo:hi].sum(); }
  endclass

  C c;

  task automatic show(int lo, int hi);
    int ret;
    c.lo = lo;
    c.hi = hi;
    c.n = 7;
    ret = c.randomize();
    $display("[%0d:%0d] returned %0d: %0d", lo, hi, ret, c.n);
  endtask

  initial begin
    c = new;
    show(0, 1);
    show(2, 3);
  end
endmodule
