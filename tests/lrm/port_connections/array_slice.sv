// 23.3.3.5, 7.4.5: a slice of an unpacked array is an array of its elements, and
// can be connected to a port of that size.
module child(input var int p[0:1]);
endmodule

module top;
  int a[0:3];
  child c(a[1:2]);

  initial begin
    for (int i = 0; i < 4; i++) a[i] = i;
    #1 $display("%0d %0d", c.p[0], c.p[1]);
    a[2] = 20;
    #1 $display("%0d %0d", c.p[0], c.p[1]);
  end
endmodule
