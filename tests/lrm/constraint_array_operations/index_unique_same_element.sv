// A variable that a unique list reaches twice is one member of the group (ruling on 18.5.4). With
// y == z the group has one member and the constraint has no effect, so all 16 pairs of indexes
// are possible. With y != z the two elements differ.
module t;
  class C;
    rand bit [1:0] y, z;
    rand bit a[4];
    constraint u { unique {a[y], a[z]}; }
  endclass

  C c;
  bit failed, equal;
  bit seen[16];
  int pairs;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.y != c.z && c.a[c.y] == c.a[c.z]) equal = 1;
      seen[{c.y, c.z}] = 1;
    end
    foreach (seen[k]) if (seen[k]) pairs++;
    $display("failed: %0d", failed);
    $display("different elements with the same value: %0d", equal);
    $display("pairs of indexes: %0d", pairs);
  end
endmodule
