module t;
  string a, s;
  initial begin
    a = "ab";
    s = {-1{a}};
  end
endmodule
