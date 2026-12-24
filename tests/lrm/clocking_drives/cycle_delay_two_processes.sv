// 14.11: a cycle delay delays the calling process, so two processes in the same
// ## statement count separately.
module t;
  bit clk;
  default clocking cb @(posedge clk); endclocking
  initial repeat (6) #5 clk = !clk;
  task automatic pause(int n);
    ##n;
    $display("%0d: %0d cycles", $time, n);
  endtask
  initial fork
    pause(3);
    pause(1);
  join
endmodule
