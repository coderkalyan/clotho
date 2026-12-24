// 16.14.1, 16.14.3, 40.5.2: an attempt undecided at the end of the simulation runs no action and no
// default $error, whether its property is weak or strong.
module top;
  bit clk, a, b;

  assert property (@(posedge clk) a ##1 b)
    $display("weak sequence: pass"); else $display("weak sequence: fail");
  assert property (@(posedge clk) always a)
    $display("always: pass"); else $display("always: fail");
  assert property (@(posedge clk) s_eventually b)
    $display("s_eventually: pass"); else $display("s_eventually: fail");
  assert property (@(posedge clk) s_eventually b);  // a default $error would go to stderr
  cover property (@(posedge clk) nexttime b) $display("cover: pass");

  initial
    expect (@(posedge clk) a ##1 b)
      $display("expect: pass");
    else
      $display("expect: fail");

  initial begin
    a = 1;
    #5 clk = 1;
    #5 $display("done");
    $finish;
  end
endmodule
