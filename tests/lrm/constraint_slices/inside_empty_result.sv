// If no match is found, inside returns 0 (11.4.13), so over an empty slice (7.10.1) it is always
// 0 and causes no error. The queue holds every value of x, so over the whole queue it is
// always 1.
module t;
  class C;
    rand bit [1:0] x;
    rand bit hit;
    bit [1:0] q[$] = {0, 1, 2, 3};
    int lo, hi;
    constraint c { hit == (x inside {q[lo:hi]}); }
  endclass

  C c;

  task automatic show(int lo, int hi);
    bit failed;
    bit seen[2];
    c.lo = lo;
    c.hi = hi;
    repeat (100) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.hit] = 1;
    end
    $write("[%0d:%0d] failed %0d, results:", lo, hi, failed);
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  endtask

  initial begin
    c = new;
    show(0, 3);
    show(0, 1);
    show(2, 1);
    show(4, 6);
  end
endmodule
