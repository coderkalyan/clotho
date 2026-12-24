// 11.4.1, 11.6.1: the 16-bit target widens b + c, which keeps its carry: 1000 / 300.
module top;
  logic [15:0] w;
  logic [7:0] b, c;
  initial begin
    w = 1000;
    b = 200;
    c = 100;
    w /= b + c;
    $display("w=%0d", w);
  end
endmodule
