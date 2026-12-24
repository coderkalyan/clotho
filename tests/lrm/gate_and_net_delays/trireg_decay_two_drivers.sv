// 28.16.2.1: the decay begins when the last of the drivers turns off.
module top;
  logic en1 = 1, en2 = 1;
  trireg #(0, 0, 50) c;
  assign c = en1 ? 1'b1 : 1'bz;
  assign c = en2 ? 1'b1 : 1'bz;
  always @(c) if ($time >= 100) $display("%0d c=%b", $time, c);
  initial begin
    #100 en1 = 0;
    #20 en2 = 0;
    #100 $finish;
  end
endmodule
