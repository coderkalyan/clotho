// 23.8.1, example 1: a function of the compilation unit can be declared after its use.
task t;
  int x;
  x = f(1);
  $display("%0d", x);
endtask

function int f(int y);
  return y + 1;
endfunction

module top;
  initial t();
endmodule
