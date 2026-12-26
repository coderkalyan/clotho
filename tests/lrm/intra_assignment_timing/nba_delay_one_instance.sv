// LRM 9.4.5, 23.3.3.2: two instances of a module write their own variables. One of the variables
// has delayed updates from outside as well.
module m (ref logic [3:0] x, input int k);
  initial #1 x <= k[3:0];
endmodule

module top;
  logic [3:0] a = 0, b = 0;
  m ma(a, 3);
  m mb(b, 5);

  initial begin
    a[3] <= #1 1;
    a <= #3 9;
    #2 $display("%0d %0d", a, b);
    #2 $display("%0d %0d", a, b);
  end
endmodule
