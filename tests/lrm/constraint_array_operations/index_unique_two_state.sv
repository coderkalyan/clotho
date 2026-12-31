// Two elements of a state array, each by a random index of its own, in one `unique` group: they
// differ in value (18.5.4). Equal values at two positions exclude that pair of indexes.
module t;
  class C;
    bit [3:0] s[3] = '{5, 5, 7};
    rand bit [1:0] y, z;
    constraint c { unique {s[y], s[z]}; y != z; }
  endclass
  C c = new;
  bit seen[16];
  int failed;
  initial begin
    repeat (400) begin
      if (!c.randomize()) failed++;
      seen[{c.y, c.z}] = 1;
    end
    $display("failed: %0d", failed);
    foreach (seen[k]) if (seen[k]) $write("%0d%0d ", k / 4, k % 4);
    $display("");
  end
endmodule
