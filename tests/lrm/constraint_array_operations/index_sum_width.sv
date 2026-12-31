// An index expression is self-determined (11.5.1), so the sum of two 2-bit variables has 2 bits and
// wraps (11.6.1). 1 + 3, 2 + 2 and 3 + 1 select a[0]. With more bits, 4 would be outside the array.
module t;
  class C;
    rand bit [1:0] y, z;
    bit [3:0] a[4] = '{5, 1, 1, 1};
    constraint c { a[y + z] == 5; }
  endclass

  C c;
  bit failed;
  bit seen[16];

  initial begin
    c = new;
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
