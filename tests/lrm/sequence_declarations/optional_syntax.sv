// 16.8: the optional parts of the syntax of a declaration and of an instance.
module top;
  bit clk;
  bit a, b;
  int n;
  bit [1:6] ta = 6'b100110;
  bit [1:6] tb = 6'b011001;
  bit [1:6] parens_hit, semicolon_hit, label_hit;

  sequence parens();
    a ##1 b;
  endsequence

  sequence no_semicolon;
    a ##1 b
  endsequence

  sequence labeled;
    a ##1 b;
  endsequence : labeled

  cover property (@(posedge clk) parens()) parens_hit[n] = 1;
  cover property (@(posedge clk) no_semicolon) semicolon_hit[n] = 1;
  cover property (@(posedge clk) labeled) label_hit[n] = 1;

  initial begin
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      b = tb[n];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("empty parentheses:     %b", parens_hit);
    $display("no semicolon:          %b", semicolon_hit);
    $display("name after the end:    %b", label_hit);
  end
endmodule
