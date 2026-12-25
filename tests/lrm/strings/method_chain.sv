// A method can be called on a string that a method or a cast returns.
module t;
  string s, u;
  initial begin
    s = "hello";
    u = s.substr(1, 3).toupper();
    $display("string method [%s]", u);
    $display("int method %0d", s.substr(1, 3).len());
    $display("cast %0d", string'("abc").len());
  end
endmodule
