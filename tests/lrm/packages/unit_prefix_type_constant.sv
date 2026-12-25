// 3.12.1: $unit:: serves a type name and a constant expression, past the local names that hide them.
typedef logic [3:0] word_t;
localparam int W = 6;

module top;
  typedef logic [7:0] word_t;
  localparam int W = 2;
  word_t a;
  $unit::word_t b;
  logic [$unit::W-1:0] c;
  initial begin
    $display("local type %0d", $bits(a));
    $display("$unit type %0d", $bits(b));
    $display("$unit constant %0d", $bits(c));
  end
endmodule
