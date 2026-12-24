module t;
  string s = "a", u = "b";
  int i = 1;
  logic one = 1'b1;
  initial begin
    $display("%s", one ? s : i);
  end
endmodule
