// An x is no match of b, but the rest of the delay range stays open: an attempt
// fails only when its last tick has passed without b, and passes if b comes before.
// a is always true; b is x at ticks 0 to 2, 1 at tick 3, x at 4 and 0 at 5.
//   from tick 0: x, x, fails at 2     from tick 1: x, 1, passes at 3
//   from tick 2: 1, passes at 3       from tick 3: x, 0, fails at 5
// The attempts from ticks 4 and 5 are undecided at the end and print nothing.
module top;
  bit clk;
  bit a = 1;
  logic b;
  int tick;
  localparam logic [0:5] B = 6'bxxx1x0;

  assert property (@(posedge clk) first_match(a ##[1:2] b))
    $display("pass at %0d", tick);
  else
    $display("fail at %0d", tick);

  initial begin
    for (tick = 0; tick < 6; tick++) begin
      b = B[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
