// substr() returns "" for bounds outside the string or in the wrong order; it
// does not clip them.
module t;
  string s, e, u;
  initial begin
    s = "hello";
    u = s.substr(-1, 2);
    $display("i < 0 [%s] %0d", u, u.len());
    u = s.substr(3, 2);
    $display("j < i [%s] %0d", u, u.len());
    u = s.substr(1, 5);
    $display("j = len [%s] %0d", u, u.len());
    u = e.substr(0, 0);
    $display("empty [%s] %0d", u, u.len());
  end
endmodule
