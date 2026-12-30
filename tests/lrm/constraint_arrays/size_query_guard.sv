// $size of the random array is not random, so the guard removes the last
// iteration, which would refer to a[4].
module top;
  class C;
    rand bit [1:0] a[4];
    constraint c { foreach (a[k]) (k < $size(a) - 1) -> a[k + 1] > a[k]; }
  endclass

  C c;
  int fails, wrong;

  initial begin
    c = new;
    repeat (20) begin
      if (c.randomize() != 1) fails++;
      foreach (c.a[i]) if (c.a[i] != i) wrong++;
    end
    $display("fails=%0d wrong=%0d", fails, wrong);
  end
endmodule
