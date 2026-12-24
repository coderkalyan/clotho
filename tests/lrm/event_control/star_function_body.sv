// 9.4.2.2 and 9.2.2.2.2: @* waits for the arguments of a function that the
// statement calls, not for other variables that the function reads.
module top;
  int a = 0, g = 0, y = 0;

  function int add_g(input int x);
    return x + g;
  endfunction

  always @* begin
    y = add_g(a);
    $display("ran at %0d", $time);
  end

  initial begin
    #1 g = 1;
    #1 a = 1;
  end
endmodule
