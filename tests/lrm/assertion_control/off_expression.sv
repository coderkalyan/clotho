// 20.11, 16.3: an immediate assertion that is Off is not executed, so its expression is not evaluated.
module top;
  function bit evaluate();
    $display("evaluated");
    return 1;
  endfunction

  task check;
    a1: assert (evaluate()) $display("pass");
  endtask

  initial begin
    $assertoff;
    check;
    $asserton;
    $display("on");
    check;
  end
endmodule
