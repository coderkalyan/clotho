// 18.14.1: each static process of a module instance is seeded with the next
// value of its initialization RNG, so its processes differ. A generate block
// has no initialization RNG of its own: its processes take theirs from the
// module instance.
module top;
  bit [3:0][31:0] a, b;
  bit [3:0][31:0] g [2];

  initial
    for (int i = 0; i < 4; i++) a[i] = $urandom;

  initial
    for (int i = 0; i < 4; i++) b[i] = $urandom;

  for (genvar k = 0; k < 2; k++) begin : blk
    initial
      for (int i = 0; i < 4; i++) g[k][i] = $urandom;
  end

  initial begin
    #1;
    $display("processes differ: %b", a != b);
    $display("processes of two generate blocks differ: %b", g[0] != g[1]);
  end
endmodule
