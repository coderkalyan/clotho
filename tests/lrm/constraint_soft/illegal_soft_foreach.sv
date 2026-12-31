// soft is followed by an expression or a dist, so it cannot stand before a foreach.
module t;
  class C;
    rand bit [1:0] a[2];
    constraint c { soft foreach (a[i]) a[i] == 1; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
