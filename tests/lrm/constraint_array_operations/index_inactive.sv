// An inactive index is state (18.8): it keeps its value, and the constraint applies to the
// element it selects.
module t;
  class C;
    rand bit [1:0] i;
    rand bit [1:0] a[4];
    constraint c { a[i] == 3; }
  endclass

  C c;
  bit failed, changed, wrong, other_differs;

  initial begin
    c = new;
    c.i = 2;
    c.i.rand_mode(0);
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      if (c.i != 2) changed = 1;
      if (c.a[2] != 3) wrong = 1;
      if (c.a[0] != 3) other_differs = 1;
    end
    $display("failed: %0d", failed);
    $display("index changes: %0d", changed);
    $display("wrong element: %0d", wrong);
    $display("other element is free: %0d", other_differs);
  end
endmodule
