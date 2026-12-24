// Delays and repetition counts are exact, can be any constant expression, and
// include both bounds of a range, which may be equal. a is true at tick 0 and b at
// ticks 1 to 4, one tick before and one after the ticks that match.
module top;
  localparam int N = 3;
  bit clk, a, b;
  int tick;
  string name, paren, range, equal_range;
  string rep, rep_range, rep_equal_range, goto_rep;
  localparam bit [0:5] A = 6'b100000;
  localparam bit [0:5] B = 6'b011110;

  cover sequence (@(posedge clk) a ##N b) name = {name, $sformatf(" %0d", tick)};
  cover sequence (@(posedge clk) a ##(N - 1) b) paren = {paren, $sformatf(" %0d", tick)};
  cover sequence (@(posedge clk) a ##[N - 1:N] b) range = {range, $sformatf(" %0d", tick)};
  cover sequence (@(posedge clk) a ##[2:2] b) equal_range = {equal_range, $sformatf(" %0d", tick)};
  cover sequence (@(posedge clk) a ##1 b[*N - 1]) rep = {rep, $sformatf(" %0d", tick)};
  cover sequence (@(posedge clk) a ##1 b[*N - 1:N]) rep_range = {rep_range, $sformatf(" %0d", tick)};
  cover sequence (@(posedge clk) a ##1 b[*2:2]) rep_equal_range = {rep_equal_range, $sformatf(" %0d", tick)};
  cover sequence (@(posedge clk) a ##1 b[->N - 1]) goto_rep = {goto_rep, $sformatf(" %0d", tick)};

  initial begin
    for (tick = 0; tick < 6; tick++) begin
      a = A[tick]; b = B[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("##N:%s", name);
    $display("##(N - 1):%s", paren);
    $display("##[N - 1:N]:%s", range);
    $display("##[2:2]:%s", equal_range);
    $display("[*N - 1]:%s", rep);
    $display("[*N - 1:N]:%s", rep_range);
    $display("[*2:2]:%s", rep_equal_range);
    $display("[->N - 1]:%s", goto_rep);
    $finish;
  end
endmodule
