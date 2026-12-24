// 28.16.2.1 a: with a decay time of 0 the charge is lost as soon as the driver turns off.
module top;
  logic en = 1;
  trireg #(0, 0, 0) c;
  assign c = en ? 1'b1 : 1'bz;
  always @(c) if ($time >= 100) $display("%0d c=%b", $time, c);
  initial begin
    #100 en = 0;
    #20 $finish;
  end
endmodule
