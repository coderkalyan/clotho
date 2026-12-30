// A unique constraint implied by a random expression applies only where that is true
// (18.5.4, 18.5.5).
module t;
  class C;
    rand bit s, a, b;
    constraint u { s -> unique {a, b}; }
  endclass

  C c;
  bit seen[8];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[{c.s, c.a, c.b}] = 1;
    end
    $display("failed: %0d", failed);
    $write("sab:");
    foreach (seen[i]) if (seen[i]) $write(" %3b", 3'(i));
    $write("\n");
  end
endmodule
