// 7.12.3: sum() without a with clause needs an addition defined for the element type.
module top;
  string s[] = '{"ab", "cde"};
  int y;
  initial begin
    y = s.sum();
    $display("y=%0d", y);
  end
endmodule
