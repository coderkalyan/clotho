// 13.4.1: outside the function, F.member names a variable in the scope F and
// calls nothing; F().member is a member of the returned object.
class A;
  int member = 1;
endclass

module top;
  A a;

  function A F();
    int member;
    a = new();
    return a;
  endfunction

  initial begin
    $display("%0d", F.member);
    $display("%0d", a == null);
    $display("%0d", F().member);
  end
endmodule
