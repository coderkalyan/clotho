// Every element depends on the one before it, so a[0] fixes all 100 elements.
module top;
  class C;
    rand bit [6:0] a[100];
    constraint c {
      a[0] == 99;
      foreach (a[i]) i > 0 -> a[i] == a[i - 1] - 1;
    }
  endclass

  C c;
  int ok, wrong;

  initial begin
    c = new;
    ok = c.randomize();
    foreach (c.a[i]) if (c.a[i] != 99 - i) wrong++;
    $display("ok=%0d wrong=%0d", ok, wrong);
  end
endmodule
