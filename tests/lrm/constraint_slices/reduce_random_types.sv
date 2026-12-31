// A reduction over random elements has the element type (7.12.3, 18.5.7.2). In two bits, 3 + u[2]
// is 1 only for u[2] == 2, by wrapping. As a byte, 1 + s[2] is -3 only for s[2] == -4.
module t;
  class C;
    rand bit [1:0] u[$] = {0, 0, 0};
    rand byte s[$] = {0, 0, 0};
    int lo = 1, hi = 2;
    constraint wraps { u[lo:hi].sum() == 1; u[1] == 3; }
    constraint negative { s[lo:hi].sum() == -3; s[1] == 1; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: u[2] %0d, s[2] %0d", ret, c.u[2], c.s[2]);
  end
endmodule
