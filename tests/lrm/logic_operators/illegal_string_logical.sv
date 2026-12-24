module t;
  string s = "a", u = "b";
  int i = 1;
  logic one = 1'b1;
  initial begin
    $display("%b", s && one);
  end
endmodule
