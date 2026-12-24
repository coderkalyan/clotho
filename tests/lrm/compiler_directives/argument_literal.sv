// An actual argument is substituted literally, for every use of the formal
// (22.5.1): it gets no parentheses and is evaluated once per use.
`define DOUBLE(x) x * 2
`define TWICE(x) ((x) + (x))
module t;
  int calls = 0;
  int sum;
  function int count();
    calls = calls + 1;
    return calls;
  endfunction
  initial begin
    $display("%0d", `DOUBLE(1 + 2));
    sum = `TWICE(count());
    $display("%0d %0d", sum, calls);
  end
endmodule
