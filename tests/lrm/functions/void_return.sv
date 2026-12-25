// 13.4.1, 12.8: a void function is called as a statement, and a return without
// an expression leaves it.
module top;
  function void f(int a);
    if (a == 0) begin
      $display("zero");
      return;
    end
    $display("nonzero");
  endfunction

  initial begin
    f(0);
    f(1);
  end
endmodule
