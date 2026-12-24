// 28.16.2.1, 6.6.7: each bit of a vector trireg decays from when its own driver turned off.
module top;
  logic [1:0] en = 2'b11;
  trireg [1:0] #(0, 0, 50) c;
  assign c[0] = en[0] ? 1'b1 : 1'bz;
  assign c[1] = en[1] ? 1'b1 : 1'bz;
  always @(c) if ($time >= 100) $display("%0d c=%b", $time, c);
  initial begin
    #100 en = 2'b10;
    #20 en = 2'b00;
    #100 $finish;
  end
endmodule
