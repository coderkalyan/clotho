// All matches that end at the earliest tick are matches of first_match. a ##2 b
// and c ##2 d both end at tick 2, a ##3 b at tick 3.
module top;
  bit clk, a, b, c, d;
  int tick;
  localparam bit [0:4] A = 5'b10000;
  localparam bit [0:4] B = 5'b00110;
  localparam bit [0:4] C = 5'b10000;
  localparam bit [0:4] D = 5'b00100;

  cover sequence (@(posedge clk) first_match((a ##[2:3] b) or (c ##[1:2] d))) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 5; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick]; d = D[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
