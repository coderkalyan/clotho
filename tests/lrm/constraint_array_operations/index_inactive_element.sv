// An inactive element of a random array is state (18.8). a[1] keeps the value 2, so the random
// index cannot select it where the element must be 3. The other elements are solved with the index.
module t;
  class C;
    rand bit [1:0] y;
    rand bit [1:0] a[3];
    constraint c { a[y] == 3; }
  endclass

  C c;
  bit failed, changed, wrong;
  bit seen[4];

  initial begin
    c = new;
    c.a[1] = 2;
    c.a[1].rand_mode(0);
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[1] != 2) changed = 1;
      seen[c.y] = 1;
      if (c.y > 2) wrong = 1;
      else if (c.a[c.y] != 3) wrong = 1;
    end
    $display("failed: %0d", failed);
    $display("inactive element changes: %0d", changed);
    $display("wrong element: %0d", wrong);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
