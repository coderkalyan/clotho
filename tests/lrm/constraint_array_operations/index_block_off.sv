// While the block with a[y] is off it is not considered (18.9), and y takes all its values, also
// those outside the array. When the block is on again, it limits y again.
module t;
  class C;
    rand bit [2:0] y;
    bit [3:0] a[3] = '{5, 1, 5};
    constraint c { a[y] == 5; }
  endclass

  C c;
  bit failed;
  bit seen_off[8], seen_on[8];

  initial begin
    c = new;
    c.c.constraint_mode(0);
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      seen_off[c.y] = 1;
    end
    c.c.constraint_mode(1);
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen_on[c.y] = 1;
    end
    $display("failed: %0d", failed);
    $write("off:");
    foreach (seen_off[j]) if (seen_off[j]) $write(" %0d", j);
    $write("\non:");
    foreach (seen_on[j]) if (seen_on[j]) $write(" %0d", j);
    $write("\n");
  end
endmodule
