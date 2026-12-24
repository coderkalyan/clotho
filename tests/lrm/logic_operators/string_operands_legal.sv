module t;
  string s = "a", u = "b";
  int i = 1;
  logic one = 1'b1;
  initial begin
    $display("%b", s == u);
    $display("%b", i && one);
    $display("%s", one ? s : u);
    $display("%0d", s != "" ? 1 : 2);
  end
endmodule
