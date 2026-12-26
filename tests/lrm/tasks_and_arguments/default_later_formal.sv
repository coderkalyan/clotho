// 13.5.3: a default is evaluated in the scope that contains the subroutine declaration, so it
// cannot read a formal that comes after it. The declaration is wrong even if no call uses it.
module t;
  task show(input int a = b, input int b = 0);
    $display("%0d %0d", a, b);
  endtask
  initial show(1, 2);
endmodule
