// An x in a bound of a queue slice in a unique group is an evaluation error (18.3, ruling). The
// slice is not taken as empty, which would leave a group of one member and no effect (18.5.4).
module t;
  class C;
    rand bit [3:0] x;
    bit [3:0] q[$] = {1, 2, 3};
    integer hi;
    constraint c { unique {x, q[0:hi]}; }
  endclass

  C c;

  task automatic show(integer hi);
    int ret;
    c.hi = hi;
    ret = c.randomize();
    $display("[0:%0d] returned %0d", hi, ret);
  endtask

  initial begin
    c = new;
    show('x);
    show(2);
  end
endmodule
