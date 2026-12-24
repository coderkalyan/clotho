// A non-ANSI port can be declared ref: it is the connected variable itself, so a
// write on either side is seen on the other at once.
module m(r, .s(v));
  ref int r;
  ref logic [3:0] v;
  task bump();
    r = r + 1;
    v = ~v;
  endtask
endmodule

module top;
  int i;
  logic [3:0] n;
  m u(.r(i), .s(n));
  initial begin
    #1;
    i = 7;
    n = 4'b0011;
    $display("inside %0d %b", u.r, u.v);
    u.bump();
    $display("outside %0d %b", i, n);
  end
endmodule
