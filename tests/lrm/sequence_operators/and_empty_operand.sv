// An empty match of one operand of and is a match, and the other operand sets the
// end. a is false at tick 1, where b is true; b is false at tick 3, where a is true.
module top;
  bit clk, a, b, c;
  int tick;
  localparam bit [0:3] A = 4'b0001;
  localparam bit [0:3] B = 4'b0100;
  localparam bit [0:3] C = 4'b1010;

  cover property (@(posedge clk) c ##1 (a[*0:1] and b)) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 4; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
