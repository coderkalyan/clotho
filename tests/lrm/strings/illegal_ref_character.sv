module t;
  string s;
  function automatic void f(ref byte c);
    c = "X";
  endfunction
  initial begin
    s = "abc";
    f(s[0]);
  end
endmodule
