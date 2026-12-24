// 6.6, 6.7.1: the undriven bits of a net are z to whatever reads the net.
module top;
  wire [3:0] w;
  assign w[1:0] = 2'b10;
  wire [3:0] c = w;
  wire [3:0] d;
  assign d = w;
  assign d = 4'b0000;
  logic [3:0] b, n;
  initial begin
    #1 b = w;
    n <= w;
    #1;
    $display("net declaration %b", c);
    $display("one of two drivers %b", d);
    $display("blocking %b", b);
    $display("nonblocking %b", n);
  end
endmodule
