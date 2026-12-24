// 11.3.5, 11.4.11, 12.4: ?: evaluates only the selected arm, and both arms if the
// condition is ambiguous. A 1 bit makes the condition true despite an x bit.
module t;
  logic zero = 1'b0, one = 1'b1, unk = 1'bx;
  logic [3:0] nonzero = 4'b1x00;
  logic [3:0] r;
  int first, second;
  function automatic logic [3:0] f();
    first++;
    return 4'b0011;
  endfunction
  function automatic logic [3:0] g();
    second++;
    return 4'b0101;
  endfunction
  initial begin
    first = 0; second = 0; r = one ? f() : g();
    $display("1: %b first %0d second %0d", r, first, second);
    first = 0; second = 0; r = zero ? f() : g();
    $display("0: %b first %0d second %0d", r, first, second);
    first = 0; second = 0; r = unk ? f() : g();
    $display("x: %b first %0d second %0d", r, first, second);
    first = 0; second = 0; r = nonzero ? f() : g();
    $display("1x00: %b first %0d second %0d", r, first, second);
  end
endmodule
