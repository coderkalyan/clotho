// A size that the call chooses is state in a bound (18.4, 20.7, ruling), also in a constraint on
// the size of another array. Here the size of e depends on that of d, and the size of f on both,
// so the sizes are chosen in the order d, e, f. For count 0 the slice of q is q[0:-1], which is
// empty (7.10.1), and e has no elements.
module t;
  class C;
    rand bit d[], e[], f[];
    int q[$] = {1, 2, 3, 4, 5};
    int s[] = '{1, 2, 3, 4, 5};
    int count;
    constraint size_f { f.size() == s[$size(e) - $size(d) +: 2].sum() - 1; }
    constraint size_e { e.size() == q[0:$size(d)-1].sum(); }
    constraint size_d { d.size() == count; }
  endclass

  C c;

  task automatic show(int count);
    int ret;
    c.count = count;
    ret = c.randomize();
    $display("count %0d returned %0d: %0d %0d %0d",
             count, ret, c.d.size(), c.e.size(), c.f.size());
  endtask

  initial begin
    c = new;
    show(1);
    show(2);
    show(0);
    show(1);
  end
endmodule
