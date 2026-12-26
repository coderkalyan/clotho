// 13.5.3: a default is evaluated in the scope that contains the subroutine declaration, so it
// cannot read a variable that the subroutine declares.
module t;
  function automatic int f(input int a = l);
    int l = 1;
    return a + l;
  endfunction
  initial $display("%0d", f(2));
endmodule
