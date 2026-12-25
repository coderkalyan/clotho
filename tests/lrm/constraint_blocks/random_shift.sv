// A shift amount can be a random variable, as in 1 << n (18.3).
module t;
  class C;
    rand bit [2:0] n;
    rand bit [7:0] d;
    constraint c { d == 1 << n; }
  endclass

  C c;
  bit seen[8];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1 || c.d != 1 << c.n) failed = 1;
      seen[c.n] = 1;
    end
    $display("failed: %0d", failed);
    $write("n:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
