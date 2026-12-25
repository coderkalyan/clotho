// A prototype in a derived class replaces the inherited constraint of its name. Without an
// external block it is then empty (18.5.2, 18.5.1).
module t;
  class B;
    rand bit [1:0] x;
    constraint c { x == 1; }
  endclass

  class D extends B;
    constraint c;
  endclass

  D d;
  bit seen[4];
  bit failed;

  initial begin
    d = new;
    repeat (1000) begin
      if (d.randomize() != 1) failed = 1;
      seen[d.x] = 1;
    end
    $display("failed: %0d", failed);
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
