// 20.7: a query of a fixed-size array is a constant expression, also when the
// array is a variable.
module top;
  typedef logic [16:1] Word;
  Word Ram[0:9];
  localparam int D = 2;
  localparam int L = $left(Ram, D);
  localparam int R = $right(Ram, D);
  localparam int LO = $low(Ram);
  localparam int HI = $high(Ram);
  localparam int I = $increment(Ram);
  localparam int S = $size(Ram, D);
  localparam int N = $dimensions(Ram);
  localparam int U = $unpacked_dimensions(Ram);
  localparam int E = $size(Ram[0]);
  logic [$size(Ram)-1:0] mask;
  string branch;
  if ($size(Word) == 16) begin : g
    initial branch = "sixteen";
  end
  else begin : g
    initial branch = "other";
  end
  initial begin
    #1;
    mask = '1;
    $display("left %0d right %0d low %0d high %0d", L, R, LO, HI);
    $display("increment %0d size %0d", I, S);
    $display("dimensions %0d unpacked %0d", N, U);
    $display("element %0d", E);
    $display("range %b", mask);
    $display("generate %s", branch);
  end
endmodule
