// With a, b and y random, a[b[y]] limits y to b and the selected element of b to a (ruling),
// although 0 read outside either array would meet the constraint. The other elements of b are not
// used as an index and can be 3, which is outside a.
module t;
  class C;
    rand bit [1:0] y;
    rand bit [1:0] b[3];
    rand bit [1:0] a[3];
    constraint c { a[b[y]] != 3; }
  endclass

  C c;
  bit failed, outside, wrong, other_outside;
  bit seen[4];

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      if (c.y > 2) outside = 1;
      else if (c.b[c.y] > 2) outside = 1;
      else if (c.a[c.b[c.y]] == 3) wrong = 1;
      for (int j = 0; j < 3; j++) if (j != c.y && c.b[j] == 3) other_outside = 1;
      seen[c.y] = 1;
    end
    $display("failed: %0d", failed);
    $display("index outside: %0d", outside);
    $display("wrong element: %0d", wrong);
    $display("another element of b is 3: %0d", other_outside);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
