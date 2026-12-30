// Each random index is limited to its own dimension (ruling). In particular m[0][3] is not
// m[1][0], the next element in storage order (7.4.4, 11.5.2).
module t;
  class C;
    rand bit [1:0] i, j;
    bit m[2][3] = '{'{0, 1, 0}, '{0, 0, 1}};
    constraint c { m[i][j] == 0; }
  endclass

  C c;
  bit failed;
  bit seen[16];

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[{c.i, c.j}] = 1;
    end
    $display("failed: %0d", failed);
    $write("ij:");
    foreach (seen[k]) if (seen[k]) $write(" %0d%0d", k / 4, k % 4);
    $write("\n");
  end
endmodule
