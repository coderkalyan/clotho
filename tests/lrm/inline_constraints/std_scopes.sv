// std::randomize() assigns the variables that are visible at the call: those of a function,
// of a block that hides a variable of the module, and of the module (18.12, 18.12.1).
module t;
  int a;
  int x = 7;

  function automatic void run(int lim);
    int b;
    int ret;
    ret = std::randomize(a, b) with { a == lim + 1; b == a + 1; };
    $display("function: %0d, %0d %0d", ret, a, b);
  endfunction

  initial begin
    int x;
    int ret;
    run(100);
    ret = std::randomize(x) with { x == 300; };
    $display("block: %0d, %0d, module %0d", ret, x, t.x);
  end
endmodule
