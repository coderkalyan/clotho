// 14.16.1: a drive to an inout clockvar does not change its input. Reading it
// yields the last sampled value, in the next statement and in the rest of the
// cycle; the next clocking event samples the driven value.
module t;
  bit clk;
  logic a = 0, b = 1;
  clocking cb @(posedge clk);
    inout a;
    output b;
  endclocking
  initial repeat (4) #5 clk = !clk;
  initial begin
    @(cb);
    cb.a <= 1;
    cb.b <= cb.a;
    #1 $display("a=%b b=%b cb.a=%b", a, b, cb.a);
    @(cb);
    $display("next cycle: cb.a=%b", cb.a);
  end
endmodule
