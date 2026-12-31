// $size of an array whose size the call chooses is state in a bound, and the constraint uses the
// chosen size (18.4, 20.7, ruling), also when the slice is of another array. For count 0 the
// slice is q[0:-1], which is empty (7.10.1).
module t;
  class C;
    rand int n;
    rand bit d[];
    int q[$] = {1, 2, 4, 8, 16};
    int count;
    constraint size { d.size() == count; }
    constraint c { n == q[0:$size(d)-1].sum(); }
  endclass

  C c;

  task automatic show(int count);
    int ret;
    c.count = count;
    ret = c.randomize();
    $display("count %0d returned %0d: %0d", count, ret, c.n);
  endtask

  initial begin
    c = new;
    show(3);
    show(1);
    show(5);
    show(0);
  end
endmodule
