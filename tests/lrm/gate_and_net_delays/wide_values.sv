// 10.3.3, 28.16: a change in bit 80 alone is a change of the value; all 81 bits arrive
// after the delay.
module top;
  logic [80:0] a = {1'b1, 80'b0};
  wire [80:0] m;
  wire [80:0] #2 n;
  logic [80:0] r;
  assign #5 r = a;
  assign n = a;
  assign #6 m = a;
  assign m = 81'bz;
  initial begin
    #100 $monitor("%0d net_delay=%h variable=%h two_drivers=%h", $time, n, r, m);
    a[80] = 0;
    #20 a[80] = 1;
    #20 a = 81'h1_dead_beef_0000_0001_1234;
    #20 $finish;
  end
endmodule
