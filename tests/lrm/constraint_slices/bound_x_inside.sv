// An x in a bound of a queue slice in a set is an evaluation error (18.3, ruling). The slice is
// not taken as empty: the call returns 0 although x could equal the other member, 1. x stays 2
// (18.6.3).
module t;
  class C;
    rand bit [3:0] x;
    bit [3:0] q[$] = {1, 1, 1};
    integer lo;
    constraint c { x inside {1, q[lo:2]}; }
  endclass

  C c;

  task automatic show(integer lo);
    int ret;
    c.lo = lo;
    c.x = 2;
    ret = c.randomize();
    $display("[%0d:2] returned %0d: %0d", lo, ret, c.x);
  endtask

  initial begin
    c = new;
    show('x);
    show(1);
  end
endmodule
