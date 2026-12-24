// 6.21: a path reaches a static variable declared inside an automatic function.
module top;
  function automatic void f(input int n);
    static int s;
    s = s + n;
  endfunction

  initial begin
    f(2);
    f(3);
    $display("%0d", top.f.s);
  end
endmodule
