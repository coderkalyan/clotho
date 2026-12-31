// In obj.randomize() with, a random member selects a row of a local array of queues (18.7). unique
// excludes row 0, which repeats a value (18.5.4), and inside excludes row 2, which is empty
// (11.4.13).
module t;
  class C;
    rand bit [1:0] y;
    rand bit [3:0] x;
  endclass

  C c;
  bit failed;
  bit [15:0] seen[4];

  function automatic void run();
    bit [3:0] m[4][$];
    int ok;
    m[0] = '{1, 2, 1};
    m[1] = '{3, 4};
    m[3] = '{5};
    ok = c.randomize() with { unique {m[y]}; x inside {m[y]}; };
    if (ok != 1) failed = 1;
    seen[c.y][c.x] = 1;
  endfunction

  initial begin
    c = new;
    repeat (200) run();
    $display("failed: %0d", failed);
    for (int r = 0; r < 4; r++) begin
      $write("row %0d:", r);
      for (int k = 0; k < 16; k++) if (seen[r][k]) $write(" %0d", k);
      $write("\n");
    end
  end
endmodule
