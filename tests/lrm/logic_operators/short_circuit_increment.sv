// 11.3.5: an increment inside an operand happens only if the operand is evaluated.
module t;
  logic zero = 1'b0, one = 1'b1, r;
  int i = 0, v;
  initial begin
    r = zero && (i++ == 0);
    $display("0 && i++: %b i %0d", r, i);
    r = one && (i++ == 0);
    $display("1 && i++: %b i %0d", r, i);
    v = one ? 5 : i++;
    $display("1 ? 5 : i++: %0d i %0d", v, i);
    v = zero ? 5 : i++;
    $display("0 ? 5 : i++: %0d i %0d", v, i);
  end
endmodule
