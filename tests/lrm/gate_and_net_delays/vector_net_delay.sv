// 10.3.3, 6.6.7: the net delay of a vector net applies to each bit by its own transition.
module top;
  logic [1:0] a = 2'b01;
  wire [1:0] #(7, 3) w;
  assign w = a;
  always @(w) if ($time >= 100) $display("%0d w=%b", $time, w);
  initial begin
    #100 a = 2'b10;
    #20 $finish;
  end
endmodule
