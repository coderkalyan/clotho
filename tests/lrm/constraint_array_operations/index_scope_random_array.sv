// In std::randomize(a, y) with, the local array and its local index are both random and are solved
// together (18.12.1, 18.3): element y is 0 and no other is. y == 3 is outside the array and is
// excluded (ruling), although a read there would give 0 elsewhere (7.4.5).
module t;
  bit failed, wrong;
  bit seen[4];

  function automatic void run();
    bit [1:0] a[3];
    bit [1:0] y;
    int ok;
    ok = std::randomize(a, y) with { a[y] == 0; foreach (a[j]) (j != y) -> a[j] != 0; };
    if (ok != 1) failed = 1;
    for (int j = 0; j < 3; j++) if ((a[j] == 0) != (j == y)) wrong = 1;
    seen[y] = 1;
  endfunction

  initial begin
    repeat (200) run();
    $display("failed: %0d", failed);
    $display("wrong element: %0d", wrong);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
