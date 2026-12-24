// 11.4.9: a reduction covers every bit of an operand wider than a machine word,
// and no bit beyond it.
module t;
  logic [99:0] a;
  initial begin
    a = '1;
    $display("all ones: & %b", &a);
    a = '0;
    a[90] = 1'b1;
    a[3] = 1'b1;
    $display("bits 90 and 3 set: ^ %b", ^a);
  end
endmodule
