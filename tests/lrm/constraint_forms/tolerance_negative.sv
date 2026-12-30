// A negative tolerance gives the bounds in descending order, and they are swapped, so the
// range is not empty (11.4.13).
module t;
  class C;
    rand bit [3:0] x;
    constraint c { x inside {[10 +/- -2]}; }
  endclass

  C c;
  bit seen[16];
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
