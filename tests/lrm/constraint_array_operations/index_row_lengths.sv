// The rows of a dynamic array of queues have their own lengths. A reduction and inside use exactly
// the elements of the selected row (7.12.3, 11.4.13). An empty row has the product 1 (ruling) and
// no value for inside, so z is never 2.
module t;
  class C;
    rand bit [1:0] y, z;
    rand bit [3:0] p, x;
    bit [3:0] m[][$];
    constraint reduction { p == m[y].product(); }
    constraint membership { x inside {m[z]}; }
  endclass

  C c;
  bit failed;
  bit [15:0] seen_p[4], seen_x[4];

  initial begin
    c = new;
    c.m = new[4];
    c.m[0] = '{2, 3, 2};
    c.m[1] = '{5};
    // c.m[2] is empty.
    c.m[3] = '{1, 9};
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      seen_p[c.y][c.p] = 1;
      seen_x[c.z][c.x] = 1;
    end
    $display("failed: %0d", failed);
    for (int r = 0; r < 4; r++) begin
      $write("row %0d: product", r);
      for (int k = 0; k < 16; k++) if (seen_p[r][k]) $write(" %0d", k);
      $write(", values");
      for (int k = 0; k < 16; k++) if (seen_x[r][k]) $write(" %0d", k);
      $write("\n");
    end
  end
endmodule
