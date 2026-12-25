// 7.5.1: a size operand of zero makes the array empty, with or without an
// initialization expression.
module test;
  int d[];
  initial begin
    d = new[3];
    d = new[0];
    $display("%0d", d.size());
    d = new[2];
    d = new[0](d);
    $display("%0d", d.size());
  end
endmodule
