// 24.7: $exit in a function called from an expression terminates the calling
// thread, so neither the function nor the caller continues.
module top;
endmodule

program p1;
  int x;
  function int quit();
    $exit();
    $display("function continued");
    return 1;
  endfunction
  initial begin
    x = quit();
    $display("caller continued");
  end
endprogram

program p2;
  initial #20 $display("p2 done");
endprogram
