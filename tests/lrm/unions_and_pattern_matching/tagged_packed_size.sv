module test;
  typedef union tagged packed { bit [7:0] A; } one_t;
  typedef union tagged packed { void Invalid; int Valid; } two_t;
  typedef union tagged packed {
    void A; bit [7:0] B; bit [2:0] C; void D;
  } four_t;
  typedef union tagged packed {
    void A; bit [7:0] B; bit [2:0] C; void D; void E;
  } five_t;

  initial begin
    $display("one %0d", $bits(one_t));
    $display("two %0d", $bits(two_t));
    $display("four %0d", $bits(four_t));
    $display("five %0d", $bits(five_t));
  end
endmodule
