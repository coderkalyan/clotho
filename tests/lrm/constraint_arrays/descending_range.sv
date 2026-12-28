// The loop variable takes the declared indices 5, 4 and 3, and a[i] is the
// element with that index.
module top;
  class C;
    rand bit [2:0] a[5:3];
    constraint c { foreach (a[i]) a[i] == i; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("ok=%0d a[5]=%0d a[4]=%0d a[3]=%0d", ok, c.a[5], c.a[4], c.a[3]);
  end
endmodule
