// 13.4.4, 9.3.2: the function returns at once, and its background process does
// not start until the process that called the function blocks.
module top;
  function void f();
    fork
      $display("background");
    join_none
    $display("function");
  endfunction

  initial begin
    f();
    $display("caller");
    #1 $display("caller after delay");
  end
endmodule
