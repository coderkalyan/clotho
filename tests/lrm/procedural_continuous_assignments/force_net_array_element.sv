// 10.6.2, 7.4.2: an element of a net array is used like a net, so it can be forced.
module top;
  logic [3:0] a = 4'd5;
  wire [3:0] w [0:1];

  assign w[0] = a;
  assign w[1] = a;

  initial begin
    #1 force w[1] = 4'd9;
    #1 a = 4'd6;
    #1 $display("forced: %0d %0d", w[0], w[1]);
    release w[1];
    #1 $display("released: %0d %0d", w[0], w[1]);
  end
endmodule
