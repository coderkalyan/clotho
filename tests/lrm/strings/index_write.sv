// Writing by index replaces one character and keeps the length.
module t;
  string s;
  int i;
  initial begin
    s = "hello";
    s[0] = "j";
    i = 4;
    s[i] = "y";
    $display("[%s] %0d", s, s.len());
  end
endmodule
