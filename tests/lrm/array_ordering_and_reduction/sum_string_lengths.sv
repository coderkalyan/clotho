// 7.12.3: with a with clause, the type of the expression matters, not that of the elements.
module top;
  string s[] = '{"ab", "cde"};
  int y;
  initial begin
    y = s.sum() with (item.len());
    $display("y=%0d", y);
  end
endmodule
