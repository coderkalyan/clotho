// In std::randomize() with, unique can have a member that a random index selects from a local array
// (18.12.1, 18.5.4). x differs from that element only. y == 3 is outside the array and is excluded
// (ruling).
module t;
  bit failed, equal, other_equal;
  bit seen[4];

  function automatic void run();
    bit [1:0] a[3];
    bit [1:0] y, x;
    int ok;
    ok = std::randomize(a, y, x) with { unique {a[y], x}; };
    if (ok != 1) failed = 1;
    seen[y] = 1;
    for (int j = 0; j < 3; j++)
      if (a[j] == x) begin
        if (j == y) equal = 1;
        else other_equal = 1;
      end
  endfunction

  initial begin
    repeat (200) run();
    $display("failed: %0d", failed);
    $display("x equals the selected element: %0d", equal);
    $display("x equals another element: %0d", other_equal);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
