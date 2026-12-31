// In s[y][z], y selects an element of the unpacked array and z selects a bit of that element, with
// bit 0 the least significant (11.5.2, 11.5.1). Both can be random.
module t;
  class C;
    rand bit [1:0] y, z;
    bit [3:0] s[4] = '{4'b0001, 4'b1000, 4'b0000, 4'b0110};
    constraint c { s[y][z] == 1; }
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
