// An empty match before ##2 shortens the delay by one, so a ##1 b[*0:1] ##2 c is
// (a ##2 c) or (a ##1 b ##2 c). c is true at ticks 1 to 4.
module top;
  bit clk, a, b, c;
  int tick;
  localparam bit [0:5] A = 6'b100000;
  localparam bit [0:5] B = 6'b010000;
  localparam bit [0:5] C = 6'b011110;

  cover sequence (@(posedge clk) a ##1 b[*0:1] ##2 c) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 6; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
