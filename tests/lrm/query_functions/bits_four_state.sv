// 20.6.2: a 4-state value counts as 1 bit.
module top;
  logic [31:0]  v;
  logic [127:0] w;
  logic         s;
  integer       i;
  time          t;
  initial begin
    $display("vector %0d", $bits(v));
    $display("wide vector %0d", $bits(w));
    $display("scalar %0d", $bits(s));
    $display("integer %0d", $bits(i));
    $display("time %0d", $bits(t));
  end
endmodule
