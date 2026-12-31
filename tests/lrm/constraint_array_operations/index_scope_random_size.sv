// std::randomize(d, y) can choose the size of a local dynamic array (18.12, 18.4). The random index
// is limited to the new size (ruling). Before each call the array has 6 elements.
module t;
  bit failed, outside, wrong;
  bit seen[4][4];

  function automatic void run();
    bit [1:0] d[];
    bit [1:0] y;
    int ok;
    d = new[6];
    ok = std::randomize(d, y) with { d.size() inside {[1:3]}; d[y] != 3; };
    if (ok != 1) failed = 1;
    if (y >= d.size()) outside = 1;
    else begin
      if (d[y] == 3) wrong = 1;
      if (d.size() < 4) seen[d.size()][y] = 1;
    end
  endfunction

  initial begin
    repeat (500) run();
    $display("failed: %0d", failed);
    $display("index outside: %0d", outside);
    $display("wrong element: %0d", wrong);
    for (int n = 1; n < 4; n++) begin
      $write("size %0d:", n);
      for (int j = 0; j < 4; j++) if (seen[n][j]) $write(" %0d", j);
      $write("\n");
    end
  end
endmodule
