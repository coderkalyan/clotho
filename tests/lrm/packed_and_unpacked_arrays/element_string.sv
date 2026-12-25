module top;
  string s [3];
  string t [3];
  string u [2];
  initial begin
    s[1] = "hello";
    s[2] = "a string much longer than the others";
    t = s;
    u[0:1] = s[1:2];
    s[1] = "x";
    s[2] = "another string much longer than the others";
    $display("source [%s] [%s] [%s]", s[0], s[1], s[2]);
    $display("copy [%s] [%s] [%s]", t[0], t[1], t[2]);
    $display("slice copy [%s] [%s]", u[0], u[1]);
  end
endmodule
