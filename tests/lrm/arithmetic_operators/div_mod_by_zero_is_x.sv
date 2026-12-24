// 11.4.3, 11.3.4: when the second operand of / or % is zero, the entire result
// is x, for 2-state operands too; it becomes 0 only in a 2-state target.
module test;
  logic [7:0]   a = 8'd9, zero = 8'd0;
  int           n = 8, izero = 0;
  bit   [199:0] w = 200'd9, wzero = 200'd0, wr = '1;
  integer r;
  initial begin
    $display("logic / %b", a / zero);
    $display("logic %% %b", a % zero);
    r = n / izero + n;
    $display("int / then + %h", r);
    r = n % izero;
    $display("int %% %h", r);
    $display("200-bit bit / %h", w / wzero);
    $display("200-bit bit %% %h", w % wzero);
    wr = w / wzero;
    $display("assigned to bit %0h", wr);
  end
endmodule
