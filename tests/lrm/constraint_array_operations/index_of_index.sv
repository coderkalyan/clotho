// An index can hold a select with a random index (11.5.2). y == 1 is inside b, but b[1] is 7, which
// is outside a, so it is excluded (ruling). Read as 0, a[7] would differ from 6.
module t;
  class C;
    rand bit [1:0] y;
    bit [2:0] b[4] = '{2, 7, 0, 1};
    bit [3:0] a[4] = '{5, 6, 5, 8};
    constraint c { a[b[y]] != 6; }
  endclass

  C c;
  bit failed;
  bit seen[4];

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.y] = 1;
    end
    $display("failed: %0d", failed);
    $write("y:");
    foreach (seen[j]) if (seen[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
