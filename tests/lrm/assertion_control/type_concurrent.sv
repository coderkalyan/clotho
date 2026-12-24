// 20.11, Table 20-6: assertion type 1 selects concurrent assertions; types can be ORed.
module top;
  bit clk;
  bit v = 1;
  int concurrent_n, simple_n;

  a1: assert property (@(posedge clk) v) concurrent_n++;

  task run(string what);
    concurrent_n = 0;
    simple_n = 0;
    a2: assert (v) simple_n++;
    #5 clk = 1;
    #5 clk = 0;
    $display("%s: concurrent %0d, simple %0d", what, concurrent_n, simple_n);
  endtask

  initial begin
    $assertcontrol(4, 1);
    run("type 1 off");
    $assertcontrol(3);
    $assertcontrol(4, 14);
    run("types 14 off");
    $assertcontrol(3);
    $assertcontrol(4, 1 | 2);
    run("types 3 off");
  end
endmodule
