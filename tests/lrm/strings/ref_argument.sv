// Every kind of change to a string passed by reference is seen outside before
// the subroutine returns.
module t;
  string s;
  function automatic void f(ref string a);
    a[0] = "X";
    $display("index [%s]", s);
    a.putc(1, "Y");
    $display("putc [%s]", s);
    a = {a, "de"};
    $display("append [%s]", s);
    a.itoa(7);
    $display("itoa [%s]", s);
  endfunction
  initial begin
    s = "abc";
    f(s);
    $display("returned [%s]", s);
  end
endmodule
