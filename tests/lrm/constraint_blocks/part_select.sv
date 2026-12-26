// A constraint on a part-select restricts those bits only (18.3).
module t;
  class C;
    rand bit [3:0] a;
    constraint c { a[1:0] == 2'b01; }
  endclass

  C c;
  bit seen[16];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      seen[c.a] = 1;
    end
    $display("failed: %0d", failed);
    $write("a:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
