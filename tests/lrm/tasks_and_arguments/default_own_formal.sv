// 13.5.3: a default is evaluated in the scope that contains the subroutine declaration, so it
// cannot read its own formal.
module t;
  task show(input int a = a);
    $display("%0d", a);
  endtask
  initial show(1);
endmodule
