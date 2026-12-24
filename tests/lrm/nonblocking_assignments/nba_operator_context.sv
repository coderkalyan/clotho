// 10.4.2: the first <= of the statement assigns; a <= inside an expression compares.
module top;
  int x, y, r, q;

  initial begin
    x = 3;
    y = 5;
    r = 7;
    q = 7;
    r <= x <= y;
    q <= y <= x;
    if (x <= y) $display("compared");
    #1 $display("x=%0d y=%0d r=%0d q=%0d", x, y, r, q);
  end
endmodule
