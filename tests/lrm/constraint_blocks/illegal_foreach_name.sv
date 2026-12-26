// A loop variable does not have the name of the array.
module t;
  class C;
    rand bit [3:0] a[3], x;
    constraint c { foreach (a[a]) x > 2; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
