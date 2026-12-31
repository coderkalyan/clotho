// A block that is off (18.9) takes nothing from the lists of the blocks before it, and reads
// nothing of the arrays of its own lists.
module t;
  class Item;
    int v[2] = '{1, 1};
  endclass

  class C;
    rand bit [1:0] a[3];
    Item h;
    constraint low { a[0] < a[0:1].product(); }
    constraint other { foreach (a[i]) a[i] <= h.v.sum(); }
  endclass

  C c = new;
  bit failed, wrong;

  initial begin
    c.other.constraint_mode(0);
    repeat (100) begin
      if (!c.randomize()) failed = 1;
      if (c.a[0] >= 2'(c.a[0] * c.a[1])) wrong = 1;
    end
    $display("failed: %0d, wrong: %0d", failed, wrong);
  end
endmodule
