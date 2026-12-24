// 28.16, 28.3.5: each gate of an array delays its own output by its own transition.
module top;
  logic [1:0] a = 2'b01;
  wire [1:0] y;
  buf #(7, 3) g[1:0](y, a);
  always @(y) if ($time >= 100) $display("%0d y=%b", $time, y);
  initial begin
    #100 a = 2'b10;
    #20 $finish;
  end
endmodule
