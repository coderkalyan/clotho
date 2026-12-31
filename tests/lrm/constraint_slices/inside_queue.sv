// A slice in the set of inside adds the elements that it selects (11.4.13, 7.10.1). One that is
// empty adds nothing, so x can only be the other member, 1.
module t;
  class C;
    rand bit [3:0] x;
    bit [3:0] q[$] = {3, 5, 7, 9};
    int lo, hi;
    constraint c { x inside {1, q[lo:hi]}; }
  endclass

  C c;

  task automatic show(int lo, int hi);
    bit failed;
    bit seen[16];
    c.lo = lo;
    c.hi = hi;
    repeat (300) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x] = 1;
    end
    $write("[%0d:%0d] failed %0d:", lo, hi, failed);
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  endtask

  initial begin
    c = new;
    show(1, 2);
    show(3, 3);
    show(2, 9);
    show(-4, 0);
    show(3, 0);
    show(4, 6);
  end
endmodule
