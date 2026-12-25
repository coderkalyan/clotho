// A function called in a $monitor argument shall not write a variable that is not its own.
// The function and the call share a line because an error may be reported at either.
module top;
  int a, count;

  function int f(input int x); count = count + 1; return x; endfunction initial $monitor("%0d", f(a));

  initial #10 $finish;
endmodule
