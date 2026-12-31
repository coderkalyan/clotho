// A reduction over a slice of a random queue constrains the selected elements and no others
// (18.5.7.2, 7.10.1). and() == 15 holds only if every selected element is 15. An empty slice
// gives all ones, so it constrains nothing.
module t;
  class C;
    rand bit [3:0] q[$] = {0, 0, 0, 0, 0};
    int lo, hi;
    constraint c { q[lo:hi].and() == 4'hF; }
  endclass

  C c;

  task automatic show(int lo, int hi);
    bit failed;
    bit varies[5];
    c.lo = lo;
    c.hi = hi;
    repeat (100) begin
      if (c.randomize() != 1) failed = 1;
      foreach (varies[i]) if (c.q[i] != 15) varies[i] = 1;
    end
    $write("[%0d:%0d] failed %0d, always 15:", lo, hi, failed);
    foreach (varies[i]) if (!varies[i]) $write(" %0d", i);
    $write("\n");
  endtask

  initial begin
    c = new;
    show(1, 3);
    show(4, 9);
    show(2, 1);
    show(-1, 0);
  end
endmodule
