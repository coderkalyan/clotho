module t;
  string a, s;
  initial begin
    a = "ab";
    s = {1'bx{a}};
  end
endmodule
