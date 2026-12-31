// An x or z in a bound that a constraint reads is an evaluation error (18.3, ruling), also in a
// queue slice, which ordinary code would take as empty (7.10.1). The call returns 0 and leaves n
// as it was (18.6.3). Known values in 4-state bounds are ordinary bounds.
module t;
  class C;
    rand int n;
    int q[$] = {1, 2, 4, 8};
    logic [3:0] lo, hi;
    constraint c { n == q[lo:hi].sum(); }
  endclass

  C c;

  task automatic show(logic [3:0] lo, logic [3:0] hi);
    int ret;
    c.lo = lo;
    c.hi = hi;
    c.n = 7;
    ret = c.randomize();
    $display("[%b:%b] returned %0d: %0d", lo, hi, ret, c.n);
  endtask

  initial begin
    c = new;
    show(4'bxxxx, 4'b0010);
    show(4'b0001, 4'b001x);
    show(4'b0001, 4'bzzzz);
    show(4'b0001, 4'b0010);
  end
endmodule
