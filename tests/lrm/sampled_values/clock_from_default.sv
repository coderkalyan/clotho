// A procedure with two event controls has no inferred clock: the default clocking
// is used.
module top;
  bit clk, d;
  int v;

  default clocking cb @(posedge d);
  endclocking

  always begin
    @(posedge clk);
    @(negedge clk);
    $display("%0d: past=%0d", $time, $past(v));
  end

  initial begin
    v = 1;
    #10 clk = 1;              // 10: v=1
    #2 v = 2;
    #3 d = 1;                 // 15: v=2
    #2 v = 3;
    #3 clk = 0;               // 20: v=3
    #5;
  end
endmodule
