// The index of the random element is an element of a state array, with the value
// it has at the time of each call.
module top;
  class C;
    rand bit [1:0] a[4];
    int order[4] = '{2, 0, 3, 1};
    constraint c { foreach (order[i]) a[order[i]] == i; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("ok=%0d a=%0d %0d %0d %0d", ok, c.a[0], c.a[1], c.a[2], c.a[3]);
    c.order = '{3, 2, 1, 0};
    ok = c.randomize();
    $display("ok=%0d a=%0d %0d %0d %0d", ok, c.a[0], c.a[1], c.a[2], c.a[3]);
  end
endmodule
