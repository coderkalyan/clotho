// [->2:$] and [=2:$] accept the second occurrence and every later one. b is true
// at ticks 1, 3 and 6; [=2:$] matches at the ticks in between too.
module top;
  bit clk, a, b;
  int tick;
  string goto_rep, nonconsecutive;
  localparam bit [0:7] A = 8'b1000_0000;
  localparam bit [0:7] B = 8'b0101_0010;

  cover sequence (@(posedge clk) a ##1 b[->2:$]) goto_rep = {goto_rep, $sformatf(" %0d", tick)};
  cover sequence (@(posedge clk) a ##1 b[=2:$]) nonconsecutive = {nonconsecutive, $sformatf(" %0d", tick)};

  initial begin
    for (tick = 0; tick < 8; tick++) begin
      a = A[tick]; b = B[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("goto:%s", goto_rep);
    $display("nonconsecutive:%s", nonconsecutive);
    $finish;
  end
endmodule
