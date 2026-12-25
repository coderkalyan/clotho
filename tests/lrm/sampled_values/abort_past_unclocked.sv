// The clock of $past in an abort condition shall be explicit; the property's is not used.
module top;
  bit clk, c, ok;

  assert property (@(posedge clk) accept_on ($past(c)) ok)
    else $display("failed at %0d", $time);

  initial begin
    #10 clk = 1;
    #5 clk = 0;
    c = 1;
    #5 clk = 1;
    #5;
  end
endmodule
