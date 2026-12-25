// 11.4.4, 11.4.5, 11.4.8: an operator applied to one variable twice still
// follows its x rules.
module t;
  logic [3:0] a = 4'b10x0;
  initial begin
    $display("a == a: %b", a == a);
    $display("a != a: %b", a != a);
    $display("a <= a: %b", a <= a);
    $display("a === a: %b", a === a);
    $display("a ^ a: %b", a ^ a);
  end
endmodule
