// 35.7: exporting a function does not change what it does when SystemVerilog calls it.
module t;
  int base = 10;
  export "DPI-C" function tick;
  export "DPI-C" function fact;
  export "DPI-C" function add;
  function int tick();
    int n;
    n = n + 1;
    return n;
  endfunction
  // n is read after the inner call, so shared storage gives 1.
  function automatic int fact(int n);
    int r;
    if (n < 2) return 1;
    r = fact(n - 1);
    return n * r;
  endfunction
  function int add(int a, int b = base);
    return a + b;
  endfunction
  initial begin
    $display("static %0d", tick());
    $display("static %0d", tick());
    $display("automatic %0d", fact(5));
    $display("default %0d", add(1));
    base = 20;
    $display("default %0d", add(1));
    $display("named %0d", add(.b(5), .a(2)));
  end
endmodule
