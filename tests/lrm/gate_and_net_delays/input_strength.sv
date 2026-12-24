// 28.16: the strength of the input does not affect the delay to the output.
module top;
  logic a = 0;
  wire s, y;
  assign (weak1, weak0) s = a;
  nmos #(7, 4) g(y, s, 1'b1);
  always @(y) if ($time >= 100) $display("%0d y=%b", $time, y);
  initial begin
    #100 a = 1;
    #20 a = 0;
    #20 $finish;
  end
endmodule
