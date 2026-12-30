// A range with $ as a bound can stand beside a tolerance range (6.20.7, 11.4.13).
module t;
  class C;
    rand bit [2:0] x;
    constraint c { x inside {[$:1], [5 +/- 1]}; }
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
