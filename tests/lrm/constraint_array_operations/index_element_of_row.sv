// With two random indexes, the second is limited to the length of the row that the first selects
// (ruling). Row 2 is empty and row 3 does not exist. 0 read for a missing element would differ
// from 5.
module t;
  class C;
    rand bit [1:0] y, z;
    bit [3:0] m[3][$];
    constraint c { m[y][z] != 5; }
  endclass

  C c;
  bit failed;
  bit seen[16];

  initial begin
    c = new;
    c.m[0] = '{1};
    c.m[1] = '{1, 1, 1};
    // c.m[2] is empty.
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[{c.y, c.z}] = 1;
    end
    $display("failed: %0d", failed);
    $write("yz:");
    foreach (seen[k]) if (seen[k]) $write(" %0d%0d", k / 4, k % 4);
    $write("\n");
  end
endmodule
