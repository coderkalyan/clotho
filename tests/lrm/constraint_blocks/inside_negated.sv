// inside is an expression, so its result can be negated (11.4.13, 18.5.3).
module t;
  class C;
    rand bit [2:0] x;
    constraint c { !(x inside {[2:5]}); }
  endclass

  C c;
  bit seen[8];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.x] = 1;
    end
    $display("failed: %0d", failed);
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
