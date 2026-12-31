// The arguments of randomize are its only random variables (18.11). randomize(y) chooses an index
// for the elements as they are, and randomize(a) chooses elements for the index as it is.
module t;
  class C;
    rand bit [1:0] y;
    rand bit [1:0] a[4];
    constraint c { a[y] == 3; }
  endclass

  C c;
  bit [1:0] old[4] = '{3, 1, 3, 0};
  bit failed, array_changed, index_changed, wrong, other_differs;
  bit seen[4];

  initial begin
    c = new;
    c.a = old;
    repeat (200) begin
      if (c.randomize(y) != 1) failed = 1;
      if (c.a != old) array_changed = 1;
      seen[c.y] = 1;
    end
    c.y = 1;
    repeat (200) begin
      if (c.randomize(a) != 1) failed = 1;
      if (c.y != 1) index_changed = 1;
      if (c.a[1] != 3) wrong = 1;
      if (c.a[0] != 3) other_differs = 1;
    end
    $display("failed: %0d", failed);
    $display("randomize(y) changes a: %0d", array_changed);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $display("\nrandomize(a) changes y: %0d", index_changed);
    $display("wrong element: %0d", wrong);
    $display("other element is free: %0d", other_differs);
  end
endmodule
