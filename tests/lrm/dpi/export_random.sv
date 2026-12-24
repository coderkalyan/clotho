// 35.7, 18.13.3, 18.14.1: an exported function draws from the generator of the calling process.
module t;
  export "DPI-C" function draw;
  function int unsigned draw();
    return $urandom;
  endfunction
  process p;
  int unsigned a, b, c, d;
  initial begin
    p = process::self();
    p.srandom(42);
    a = $urandom;
    b = $urandom;
    p.srandom(42);
    c = draw();
    d = draw();
    $display("first %0d", a == c);
    $display("second %0d", b == d);
  end
endmodule
