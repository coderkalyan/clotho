// ##[2:$] keeps its minimum and has no maximum: b at tick 1 is too early, and b
// at ticks 2 and 40 both match.
module top;
  bit clk, a, b;
  int tick;

  cover sequence (@(posedge clk) a ##[2:$] b) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 42; tick++) begin
      a = (tick == 0);
      b = (tick == 1 || tick == 2 || tick == 40);
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
