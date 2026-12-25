// foreach has no more loop variables than the array has dimensions.
module t;
  class C;
    rand bit a[3];
    constraint c { foreach (a[i, j]) a[i] == 1; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
