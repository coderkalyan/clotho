// 20.11, Table 20-6: assertion type 16 selects expect statements and 1 does not.
module top;
  bit clk;
  bit v = 1;
  int expect_n, concurrent_n;

  a1: assert property (@(posedge clk) v) concurrent_n++;

  initial repeat (2) begin
    #5 clk = 1;
    #5 clk = 0;
  end

  task run(string what);
    expect_n = 0;
    concurrent_n = 0;
    expect (@(posedge clk) v) expect_n++;
    #1 $display("%s: expect %0d, concurrent %0d", what, expect_n, concurrent_n);
  endtask

  initial begin
    $assertcontrol(7, 16);
    run("type 16 pass off");
    $assertcontrol(6);
    $assertcontrol(7, 1);
    run("type 1 pass off");
  end
endmodule
