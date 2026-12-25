// f(a) changes with its argument and with a variable that only the function reads.
module top;
  int a, g;

  function int f(input int x);
    return x + g;
  endfunction

  initial begin
    $monitor("%0d: f=%0d", $time, f(a));
    #10 a = 1;
    #10 g = 5;
    #10 $finish;
  end
endmodule
