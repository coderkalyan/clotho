// The size and the sum of a queue in the object that a random index selects belong to the index
// value chosen in the call, and not to the value from before it (7.10.2.1, 7.12.3, 18.3).
module t;
  class Item;
    bit [3:0] q[$];
  endclass

  class C;
    rand bit [1:0] y;
    rand bit [3:0] n, s;
    Item h[4];
    constraint size { n == h[y].q.size(); }
    constraint reduction { s == h[y].q.sum(); }
  endclass

  C c;
  bit failed;
  bit [15:0] seen_n[4], seen_s[4];

  initial begin
    c = new;
    foreach (c.h[j]) c.h[j] = new;
    c.h[0].q = '{4, 5, 6};
    // c.h[1].q is empty.
    c.h[2].q = '{7};
    c.h[3].q = '{1, 2};
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen_n[c.y][c.n] = 1;
      seen_s[c.y][c.s] = 1;
    end
    $display("failed: %0d", failed);
    for (int r = 0; r < 4; r++) begin
      $write("y %0d: size", r);
      for (int k = 0; k < 16; k++) if (seen_n[r][k]) $write(" %0d", k);
      $write(", sum");
      for (int k = 0; k < 16; k++) if (seen_s[r][k]) $write(" %0d", k);
      $write("\n");
    end
  end
endmodule
