// 20.11, Table 20-7: the directive types select whose pass action PassOff stops.
module top;
  bit clk;
  bit v = 1;
  int assert_n, assume_n, cover_n;

  a1: assert property (@(posedge clk) v) assert_n++;
  a2: assume property (@(posedge clk) v) assume_n++;
  a3: cover property (@(posedge clk) v) cover_n++;

  task run(string what);
    assert_n = 0;
    assume_n = 0;
    cover_n = 0;
    #5 clk = 1;
    #5 clk = 0;
    $display("%s: assert %0d, assume %0d, cover %0d", what, assert_n, assume_n, cover_n);
  endtask

  initial begin
    $assertcontrol(7, 1, 1);
    run("directive 1 pass off");
    $assertcontrol(6);
    $assertcontrol(7, 1, 2);
    run("directive 2 pass off");
    $assertcontrol(6);
    $assertcontrol(7, 1, 4);
    run("directive 4 pass off");
  end
endmodule
