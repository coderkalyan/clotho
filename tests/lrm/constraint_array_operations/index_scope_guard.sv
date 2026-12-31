// In std::randomize() with, a random index can be outside a local array while a random condition is
// false, and not while it is true (18.12.1, ruling), although 0 read there would differ from 5.
module t;
  bit failed;
  bit [7:0] seen[2];

  function automatic void run();
    int a[4] = '{5, 0, 0, 0};
    bit b;
    bit [2:0] y;
    int ok;
    ok = std::randomize(b, y) with { b -> a[y] != 5; };
    if (ok != 1) failed = 1;
    seen[b][y] = 1;
  endfunction

  initial begin
    repeat (500) run();
    $display("failed: %0d", failed);
    for (int r = 0; r < 2; r++) begin
      $write("b %0d:", r);
      for (int k = 0; k < 8; k++) if (seen[r][k]) $write(" %0d", k);
      $write("\n");
    end
  end
endmodule
