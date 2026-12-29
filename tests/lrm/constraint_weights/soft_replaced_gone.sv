// The soft constraints of a replaced block no longer exist, even if nothing in the new block
// contradicts them: x is free (18.5.2, 18.5.13).
module t;
  class B;
    rand bit [1:0] x, y;
    constraint value { soft x == 1; }
  endclass

  class D extends B;
    constraint value { soft y == 2; }
  endclass

  D d;
  bit seen[4];
  bit failed;

  initial begin
    d = new;
    repeat (1000)
      if (d.randomize() == 1) seen[d.x] = 1;
      else failed = 1;
    if (failed) $display("a call failed");
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
    $display("y=%0d", d.y);
  end
endmodule
