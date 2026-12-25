// 5.7.1, 11.8.2: as an operand, an unbased unsized literal fills the size of the
// whole expression, which includes the target of an assignment.
module t;
  logic [15:0] v;
  logic [67:0] unset;
  initial begin
    v = 8'h00 | '1;
    $display("wider target %h", v);
    $display("compared %b", 16'hffff == '1);
    $display("x against all x %b", unset === 'x);
    $display("x against 1 %b", 68'h1 === 'x);
  end
endmodule
