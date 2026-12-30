// The bounds have the type of the center, which can be wider than the value. The upper bound 9
// is above every 3-bit value and is not reduced to 3 bits (11.4.13).
module t;
  class C;
    rand bit [2:0] x;
    constraint c { x inside {[6 +/- 3]}; }
  endclass

  C c;
  bit seen[8];
  bit failed;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x] = 1;
    end
    $display("failed: %0d", failed);
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
