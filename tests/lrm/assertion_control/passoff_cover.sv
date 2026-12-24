// 20.11, 16.3, 16.14.3: PassOff and PassOn control the pass statement of cover statements.
module top;
  bit clk;
  bit v = 1;
  int immediate_n, concurrent_n;

  c1: cover property (@(posedge clk) v) concurrent_n++;

  task run;
    c2: cover (v) immediate_n++;
    #5 clk = 1;
    #5 clk = 0;
    $display("immediate %0d, concurrent %0d", immediate_n, concurrent_n);
  endtask

  initial begin
    $assertpassoff;
    run;
    $assertpasson;
    run;
  end
endmodule
