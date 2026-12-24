// A clock edge that occurs while the always procedure waits inside its body is not seen.
module t;
  bit clk = 0, done = 0;
  int x = 0;
  always @(posedge clk) x = @(posedge done) x + 1;
  initial begin
    #1 clk = 1;
    #1 clk = 0;
    x = 10;
    #1 clk = 1;
    #1 $display("waiting x=%0d", x);
    #1 done = 1;
    #1 $display("done x=%0d", x);
    done = 0;
    clk = 0;
    #1 done = 1;
    #1 $display("done without a clock x=%0d", x);
    done = 0;
    clk = 1;
    #1 done = 1;
    #1 $display("next clock and done x=%0d", x);
  end
endmodule
