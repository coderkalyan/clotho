// An unpacked array in the set of inside stands for all its elements (11.4.13).
module t;
  class C;
    rand bit [3:0] x;
    bit [3:0] set[3] = '{2, 9, 12};
    constraint c { x inside {4, set}; }
  endclass

  C c;
  bit seen[16];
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
