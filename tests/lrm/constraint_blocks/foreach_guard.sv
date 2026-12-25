// A predicate on the loop variable prevents the creation of the constraint that would read
// a[4], which does not exist (18.5.7.1, 18.5.12).
module t;
  class C;
    rand bit [2:0] a[4];
    constraint c { foreach (a[i]) (i < 3) -> a[i + 1] > a[i]; }
  endclass

  C c;
  bit failed, ascending;

  initial begin
    c = new;
    ascending = 1;
    repeat (100) begin
      if (c.randomize() != 1) failed = 1;
      for (int i = 0; i < 3; i++) if (c.a[i + 1] <= c.a[i]) ascending = 0;
    end
    $display("failed: %0d", failed);
    $display("ascending: %0d", ascending);
  end
endmodule
