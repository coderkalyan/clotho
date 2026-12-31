// A soft constraint cannot be on an element of a randc array, also when a foreach selects it.
module t;
  class C;
    randc bit [1:0] a[2];
    constraint c { foreach (a[i]) soft a[i] == 1; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
