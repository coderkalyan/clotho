// The members of a unique group are x and the elements that the state bounds select at this call
// (18.5.4, 7.10.1). With an empty slice the group has one member and no effect. q has the value 3
// twice: if the slice has both, no x satisfies the constraint and every call returns 0 (18.6.3).
module t;
  class C;
    rand bit [2:0] x;
    bit [2:0] q[$] = {1, 3, 5, 3};
    int lo, hi;
    constraint c { unique {x, q[lo:hi]}; }
  endclass

  C c;

  task automatic show(int lo, int hi);
    int succeeded;
    bit seen[8];
    c.lo = lo;
    c.hi = hi;
    repeat (500)
      if (c.randomize() == 1) begin
        succeeded++;
        seen[c.x] = 1;
      end
    $write("[%0d:%0d] succeeded %0d of 500:", lo, hi, succeeded);
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  endtask

  initial begin
    c = new;
    show(0, 1);
    show(2, 2);
    show(3, 1);
    show(4, 9);
    show(1, 3);
  end
endmodule
