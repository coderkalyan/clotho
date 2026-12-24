// 14.16: a drive of one bit of a net leaves the driver of the other bits as it is:
// 'z before their first drive, and the last driven value after it.
module t;
  bit clk;
  wire [3:0] w;
  clocking cb @(posedge clk);
    output w;
  endclocking
  initial repeat (4) #5 clk = !clk;
  initial begin
    @(cb);
    cb.w[2] <= 1;
    #1 $display("bit 2: %b", w);
    @(cb);
    cb.w[0] <= 0;
    #1 $display("then bit 0: %b", w);
  end
endmodule
