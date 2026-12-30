// A foreach in the block covers the array with the size that the class's constraint gives it
// in the same call (18.5.7.1, 18.7).
module t;
  class C;
    rand bit [15:0] data[];
    constraint sizes { data.size() inside {[1:4]}; }
  endclass

  C c;
  int ret;
  bit seen[10];
  bit ok;

  // Each size goes with one combination of elements, so the sizes are equally probable. 200
  // calls miss one of them with probability below 1e-24.
  initial begin
    c = new;
    ok = 1;
    for (int n = 0; n < 200; n++) begin
      ret = c.randomize() with { foreach (data[i]) data[i] == n + i; };
      if (ret != 1 || c.data.size() < 1 || c.data.size() > 4) ok = 0;
      else seen[c.data.size()] = 1;
      foreach (c.data[i]) if (c.data[i] != n + i) ok = 0;
    end
    $write("elements: %0d, sizes:", ok);
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
