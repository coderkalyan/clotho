// Within one attempt, first_match is evaluated once from tick 1 and once from
// tick 2, and each evaluation has its own first match, at ticks 2 and 4.
module top;
  bit clk, a, b, c;
  int tick;
  localparam bit [0:5] A = 6'b100000;
  localparam bit [0:5] B = 6'b011000;
  localparam bit [0:5] C = 6'b001010;

  cover sequence (@(posedge clk) a ##[1:2] first_match(b ##[1:2] c)) $display("match at %0d", tick);

  initial begin
    for (tick = 0; tick < 6; tick++) begin
      a = A[tick]; b = B[tick]; c = C[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
