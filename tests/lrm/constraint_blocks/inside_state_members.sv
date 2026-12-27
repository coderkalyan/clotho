// The members and bounds of an inside set can be state, whose values in a call are the set
// (11.4.13, 18.5.12). Here the set is {6, [1:2]}.
module t;
  class C;
    rand bit [2:0] x;
    int s = 6, lo = 1, hi = 2;
    constraint c { x inside {s, [lo:hi]}; }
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
