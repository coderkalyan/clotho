// $sampled in a $strobe gives the value from the Preponed region of the current step, not the next.
module top;
  int cnt;
  bit clk;

  always_ff @(posedge clk) cnt <= cnt + 1;

  always @(posedge clk) $strobe("cnt=%0d sampled=%0d", cnt, $sampled(cnt));

  initial begin
    repeat (3) begin
      #10 clk = 1;
      #10 clk = 0;
    end
    #10 $finish;
  end
endmodule
