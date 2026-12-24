module t;
  string s, u;
  initial begin
    u = "abc";
    s = {u, u[0]};
  end
endmodule
