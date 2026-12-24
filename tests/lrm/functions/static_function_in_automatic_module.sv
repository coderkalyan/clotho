// 13.4, 6.21: the lifetime given in the function declaration takes the place of
// the default of the automatic module.
module automatic top;
  function static int count();
    int n;
    n++;
    return n;
  endfunction

  initial repeat (2) $display("%0d", count());
endmodule
