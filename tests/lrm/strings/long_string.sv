// A string has no fixed capacity: nothing is truncated.
module t;
  string s, d;
  int n;
  initial begin
    d = "0123456789";
    n = 1000;
    s = {n{d}};
    $display("len=%0d", s.len());
    $display("tail=%s", s.substr(9995, 9999));
  end
endmodule
