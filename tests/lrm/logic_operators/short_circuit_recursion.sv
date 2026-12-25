// 11.3.5, 11.4.7, 11.4.11: a recursion without side effects ends if the call is in
// an operand that is skipped.
module t;
  int five = 5;
  function automatic int fact(int n);
    return n <= 1 ? 1 : n * fact(n - 1);
  endfunction
  function automatic bit down(int n);
    return n == 0 || down(n - 1);
  endfunction
  initial begin
    $display("?: %0d", fact(five));
    $display("||: %b", down(five));
  end
endmodule
