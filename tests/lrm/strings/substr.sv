// substr(i, j) returns the characters at positions i through j, both included.
module t;
  string s, u;
  initial begin
    s = "hello";
    u = s.substr(1, 3);
    $display("middle [%s]", u);
    u = s.substr(2, 2);
    $display("one [%s]", u);
    u = s.substr(0, 4);
    $display("whole [%s]", u);
    $display("source [%s]", s);
  end
endmodule
