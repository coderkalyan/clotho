// 11.3.5: the bitwise, shift and comparison operators evaluate all their operands,
// even if one of them, constant or not, decides the result.
module t;
  logic [3:0] zero = 4'h0, wx = 4'bxxxx, r;
  logic unk = 1'bx;
  int calls;
  function automatic logic [3:0] f(input logic [3:0] v);
    calls++;
    return v;
  endfunction
  initial begin
    calls = 0; r = zero & f(4'h5);
    $display("0 & f(5): %b calls %0d", r, calls);
    calls = 0; r = 4'h0 & f(4'h5);
    $display("constant 0 & f(5): %b calls %0d", r, calls);
    calls = 0; r = 4'hF | f(4'h5);
    $display("constant f | f(5): %b calls %0d", r, calls);
    calls = 0; r = zero & (zero | f(4'h5));
    $display("0 & (0 | f(5)): %b calls %0d", r, calls);
    calls = 0; r = 4'h0 << f(4'h1);
    $display("constant 0 << f(1): %b calls %0d", r, calls);
    calls = 0; r = f(4'h5) << unk;
    $display("f(5) << x: %b calls %0d", r, calls);
    calls = 0; r = wx < f(4'h5);
    $display("xxxx < f(5): %b calls %0d", r, calls);
    calls = 0; r = wx == f(4'h5);
    $display("xxxx == f(5): %b calls %0d", r, calls);
  end
endmodule
