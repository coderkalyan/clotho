// 10.3.3: a change in bit 80 alone is a change of the value, and decides whether the value
// is zero and takes the fall delay; all 81 bits arrive after the delay.
module top;
  logic [80:0] a = {1'b1, 80'b0};
  wire [80:0] v;
  assign #(7, 3) v = a;
  initial begin
    #100 $monitor("%0d assign=%h", $time, v);
    a[80] = 0;
    #20 a[80] = 1;
    #20 a = 81'h1_dead_beef_0000_0001_1234;
    #20 $finish;
  end
endmodule
