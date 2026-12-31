// disable soft x discards the soft constraints of lower priority on x also if nothing contradicts
// them. Hard constraints and soft constraints of higher priority stay (18.5.13.2).
module t;
  class C;
    rand bit [2:0] x;
    constraint c {
      x < 4;
      soft x inside {2, 3};
      disable soft x;
      soft x inside {1, 2, 5};
    }
  endclass

  C c;
  bit seen[8];
  bit failed;

  initial begin
    c = new;
    repeat (1000)
      if (c.randomize() == 1) seen[c.x] = 1;
      else failed = 1;
    if (failed) $display("a call failed");
    $write("x:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
