// randomize(null) checks the loop with the current elements and changes none.
module top;
  class C;
    rand bit [1:0] a[3];
    constraint c { foreach (a[i]) i > 0 -> a[i] > a[i - 1]; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    c.a = '{0, 2, 3};
    ok = c.randomize(null);
    $display("ok=%0d a=%0d %0d %0d", ok, c.a[0], c.a[1], c.a[2]);
    c.a = '{0, 3, 2};
    ok = c.randomize(null);
    $display("ok=%0d a=%0d %0d %0d", ok, c.a[0], c.a[1], c.a[2]);
  end
endmodule
