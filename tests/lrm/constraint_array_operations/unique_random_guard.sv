// A unique constraint under a random condition holds only when the condition is true
// (18.5.4, 18.5.5).
module t;
  class C;
    rand bit on;
    rand bit [1:0] a[2];
    constraint u { on -> unique {a}; }
  endclass

  C c;
  bit failed;
  bit on_equal, on_differ, off_equal, off_differ;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.on) begin
        if (c.a[0] == c.a[1]) on_equal = 1; else on_differ = 1;
      end else begin
        if (c.a[0] == c.a[1]) off_equal = 1; else off_differ = 1;
      end
    end
    $display("failed: %0d", failed);
    $display("on: equal %0d, different %0d", on_equal, on_differ);
    $display("off: equal %0d, different %0d", off_equal, off_differ);
  end
endmodule
