// 6.21, 10.5: a static variable of a function is initialized before any initial
// procedure starts, not by the first call.
module top;
  function void f();
    static int n = 5;
    n++;
  endfunction

  initial begin
    $display("%0d", f.n);
    f();
    $display("%0d", f.n);
  end
endmodule
