// Minimal repro: Clotho ignores `default disable iff` (LRM 16.15). Three checkers see the same 4
// reset ticks then 5 live ticks (rst_n low for 4 posedges). Counts observed (assert pass actions,
// 5 live ticks expected; the fell cover counts the one real fall): chk1 default disable iff:
// Clotho p1=9 fell=2, Verilator 5.052 --assert p1=5 fell=0 [its 2-state fell sees none]; chk2 explicit
// disable iff: Clotho 5 / fell=1, Verilator 5 / 0; chk3 default only: Clotho 9, Verilator 5.
module chk1 (input logic clk, rst_n, a, b);
  default clocking cb @(posedge clk); endclocking
  default disable iff (!rst_n);
  int p1;
  assert property (1'b1) p1++;
  int f1;
  cover property ($fell(a) && $fell(b)) f1++;
  final $display("V1 default-disable p1=%0d fell=%0d", p1, f1);
endmodule
module chk2 (input logic clk, rst_n, a, b);
  int p2;
  assert property (@(posedge clk) disable iff (!rst_n) 1'b1) p2++;
  int f2;
  cover property (@(posedge clk) disable iff (!rst_n) ($fell(a) && $fell(b))) f2++;
  final $display("V2 explicit-disable p2=%0d fell=%0d", p2, f2);
endmodule
module chk3 (input logic clk, rst_n, a, b);
  default disable iff (!rst_n);
  int p3;
  assert property (@(posedge clk) 1'b1) p3++;
  final $display("V3 default-disable-only p3=%0d", p3);
endmodule
module t;
  logic clk = 0, rst_n = 0, a = 0, b = 0;
  always #5 clk = ~clk;
  chk1 u1 (clk, rst_n, a, b);
  chk2 u2 (clk, rst_n, a, b);
  chk3 u3 (clk, rst_n, a, b);
  initial begin
    repeat (4) @(negedge clk);
    rst_n = 1;
    @(negedge clk); a = 1; b = 1;
    @(negedge clk); a = 0; b = 0;
    repeat (3) @(negedge clk);
    $finish;
  end
endmodule
