// 11.4.1, 11.4.2, 13.4.1: inside a function its name is a variable, so it is a target.
module top;
  function automatic int total(int n);
    total = 0;
    for (int i = 1; i <= n; i++) total += i;
    total++;
  endfunction
  initial $display("%0d", total(4));
endmodule
