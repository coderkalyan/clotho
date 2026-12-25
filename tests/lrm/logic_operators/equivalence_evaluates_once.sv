// 11.4.7: each operand of <-> is evaluated exactly once, whatever the other is.
module t;
  logic r;
  int first, second;
  function automatic logic f(input logic v);
    first++;
    return v;
  endfunction
  function automatic logic g(input logic v);
    second++;
    return v;
  endfunction
  initial begin
    first = 0; second = 0; r = f(1'b0) <-> g(1'b0);
    $display("0 <-> 0: %b first %0d second %0d", r, first, second);
    first = 0; second = 0; r = f(1'b1) <-> g(1'b0);
    $display("1 <-> 0: %b first %0d second %0d", r, first, second);
    first = 0; second = 0; r = f(1'bx) <-> g(1'b1);
    $display("x <-> 1: %b first %0d second %0d", r, first, second);
  end
endmodule
