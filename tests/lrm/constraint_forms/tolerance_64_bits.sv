// The bounds of a tolerance range are computed in all 64 bits of the center. This range
// crosses the boundary between the low and the high 32 bits (11.4.13).
module t;
  class C;
    rand bit [63:0] x;
    constraint c { x inside {[64'h1_0000_0000 +/- 1]}; }
  endclass

  localparam bit [63:0] LOW = 64'h0_FFFF_FFFF;

  C c;
  bit seen[3];
  bit failed;

  initial begin
    c = new;
    repeat (200)
      if (c.randomize() != 1 || c.x < LOW || c.x > LOW + 2) failed = 1;
      else seen[c.x - LOW] = 1;
    $display("failed: %0d", failed);
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0h", LOW + i);
    $write("\n");
  end
endmodule
