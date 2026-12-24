// 16.17, 9.3.1: the action block is part of the expect statement, so the next statement waits for
// it, also when it is delayed.
module top;
  bit clk, a;

  initial
    repeat (2) begin
      expect (@(posedge clk) a)
        #3 $display("%0d pass", $time);
      else
        #3 $display("%0d fail", $time);
      $display("%0d after", $time);
    end

  initial begin
    a = 1;
    #5 clk = 1;
    #5 clk = 0; a = 0;
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
