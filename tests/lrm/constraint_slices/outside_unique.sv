// A slice that reaches outside its array is an evaluation error in a unique group too (18.5.12,
// ruling). The size of the slice is constant (7.4.5), so with p == 3 the group has the two
// members d[3] and d[4]. The rule for groups of fewer than two members (18.5.4) does not apply,
// and the call returns 0 because d[4] does not exist.
module t;
  class C;
    rand bit [3:0] d[] = '{0, 0, 0, 0};
    int p;
    constraint c { unique {d[p +: 2]}; }
  endclass

  C c;

  task automatic show(int p);
    int ret;
    c.p = p;
    ret = c.randomize();
    $display("d[%0d +: 2] returned %0d", p, ret);
  endtask

  initial begin
    c = new;
    show(3);
    show(2);
  end
endmodule
