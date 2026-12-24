// 13.4.2, 6.21: a variable of a static function declared automatic starts each
// call afresh, while its neighbor stays static.
module top;
  function void f();
    automatic int a;
    int s;
    a++;
    s++;
    $display("%0d %0d", a, s);
  endfunction

  initial begin
    f();
    f();
  end
endmodule
