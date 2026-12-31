// Only the arguments of std::randomize are random (18.12.1). In std::randomize(a) with, the index y
// is state: it keeps its value, and the element it selects is constrained.
module t;
  bit failed, changed, wrong, other_differs;

  function automatic void run();
    bit [1:0] a[4];
    bit [1:0] y = 2;
    int ok;
    ok = std::randomize(a) with { a[y] == 3; };
    if (ok != 1) failed = 1;
    if (y != 2) changed = 1;
    if (a[2] != 3) wrong = 1;
    if (a[0] != 3) other_differs = 1;
  endfunction

  initial begin
    repeat (200) run();
    $display("failed: %0d", failed);
    $display("index changes: %0d", changed);
    $display("wrong element: %0d", wrong);
    $display("other element is free: %0d", other_differs);
  end
endmodule
