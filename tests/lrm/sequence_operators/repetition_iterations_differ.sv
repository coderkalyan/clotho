// Each iteration is a match of its own that starts one tick after the previous one
// ends, so the delay in it can differ: one tick in the first (0 to 1) and two in the
// second (2 to 4). A named sequence is repeated in the same way.
module top;
  bit clk, a, b;
  int tick;
  string parentheses, named;
  localparam bit [0:4] A = 5'b10100;
  localparam bit [0:4] B = 5'b01001;

  sequence q;
    a ##[1:2] b;
  endsequence

  cover property (@(posedge clk) (a ##[1:2] b)[*2]) parentheses = {parentheses, $sformatf(" %0d", tick)};
  cover property (@(posedge clk) q[*2]) named = {named, $sformatf(" %0d", tick)};

  initial begin
    for (tick = 0; tick < 5; tick++) begin
      a = A[tick]; b = B[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("in parentheses:%s", parentheses);
    $display("named:%s", named);
    $finish;
  end
endmodule
