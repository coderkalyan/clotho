// In std::randomize() with, a random index selects a row of a local array of queues for a reduction
// and for inside (18.12.1, 7.12.3, 11.4.13). Row 2 is empty, so no x is inside it.
module t;
  bit failed;
  bit [15:0] seen_n[4], seen_x[4];

  function automatic void run();
    bit [3:0] m[4][$];
    bit [1:0] y;
    bit [3:0] n, x;
    int ok;
    m[0] = '{1, 2, 3};
    m[1] = '{7};
    m[3] = '{4, 4, 4};
    ok = std::randomize(y, n, x) with { n == m[y].sum(); x inside {m[y]}; };
    if (ok != 1) failed = 1;
    seen_n[y][n] = 1;
    seen_x[y][x] = 1;
  endfunction

  initial begin
    repeat (500) run();
    $display("failed: %0d", failed);
    for (int r = 0; r < 4; r++) begin
      $write("row %0d: sum", r);
      for (int k = 0; k < 16; k++) if (seen_n[r][k]) $write(" %0d", k);
      $write(", values");
      for (int k = 0; k < 16; k++) if (seen_x[r][k]) $write(" %0d", k);
      $write("\n");
    end
  end
endmodule
