// A range can have negative indices, which are valid indices of random elements.
module top;
  class C;
    rand bit [1:0] a[-2:1];
    constraint c { foreach (a[i]) a[i] == i + 2; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("ok=%0d a[-2]=%0d a[-1]=%0d a[0]=%0d a[1]=%0d",
             ok, c.a[-2], c.a[-1], c.a[0], c.a[1]);
  end
endmodule
