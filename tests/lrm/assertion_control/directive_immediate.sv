// 20.11, Table 20-7: directive type 1 selects assert, 2 cover and 4 assume.
module top;
  bit v = 1;
  int assert_n, assume_n, cover_n;

  task run(string what);
    assert_n = 0;
    assume_n = 0;
    cover_n = 0;
    a1: assert (v) assert_n++;
    a2: assume (v) assume_n++;
    a3: cover (v) cover_n++;
    $display("%s: assert %0d, assume %0d, cover %0d", what, assert_n, assume_n, cover_n);
  endtask

  initial begin
    $assertcontrol(4, 2, 1);
    run("directive 1 off");
    $assertcontrol(3);
    $assertcontrol(4, 2, 2);
    run("directive 2 off");
    $assertcontrol(3);
    $assertcontrol(4, 2, 4);
    run("directive 4 off");
  end
endmodule
