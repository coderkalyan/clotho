// 11.4.3, 11.8.2: the operands take the size of the context before the
// operator applies, so an x result has the size of the context.
module test;
  logic [3:0] one = 4'd1, zero = 4'd0, x = 4'b000x;
  logic [7:0] r;
  initial begin
    r = one + x;
    $display("one + x = %b", r);
    r = one / zero;
    $display("one / zero = %b", r);
    r = {one + x};
    $display("{one + x} = %b", r);
  end
endmodule
