// 6.21: an initializer in a static function requires the static (or automatic)
// keyword.
module top;
  function void f();
    int n = 5;
  endfunction

  initial $display("done");
endmodule
