// 9.2.2.2.1: an always_comb runs again when a plain operand of its assertion changes, but not for the
// clocking event or for a variable of the action block. Each case has its own clock, which ticks
// once before and once after a and b change.
module t;
  bit c1, c2, c3;
  bit ok = 1;
  int a, b;
  always_comb
    assert property (@(posedge c1) a != 5) $display("operand at %0d", $time);
    else $display("fail");
  always_comb
    assert property (@(posedge c2) ok) $display("clock at %0d", $time); else $display("fail");
  always_comb
    assert property (@(posedge c3) ok) $display("action %0d at %0d", b, $time);
    else $display("fail");
  initial begin
    #10 c1 = 1;
    #1 c2 = 1;
    #1 c3 = 1;
    #3 c1 = 0; c2 = 0; c3 = 0;
    #5 a = 1; b = 1;
    #10 c1 = 1;
    #1 c2 = 1;
    #1 c3 = 1;
    #10 $finish;
  end
endmodule
