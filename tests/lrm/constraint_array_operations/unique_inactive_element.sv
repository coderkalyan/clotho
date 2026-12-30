// An inactive element stays in the unique group with its current value, which the active
// elements then avoid (18.5.4, 18.8).
module t;
  class C;
    rand bit [1:0] a[3];
    constraint u { unique {a}; }
  endclass

  C c;
  bit failed, repeated, changed;

  initial begin
    c = new;
    c.a[0] = 2;
    c.a[0].rand_mode(0);
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[0] == c.a[1] || c.a[0] == c.a[2] || c.a[1] == c.a[2]) repeated = 1;
      if (c.a[0] != 2) changed = 1;
    end
    $display("failed: %0d", failed);
    $display("repeated value: %0d", repeated);
    $display("inactive element changes: %0d", changed);
  end
endmodule
