module top;
  function void fun(int j = 1, string s = "no");
    $display("%0d %s", j, s);
  endfunction
  initial begin
    fun(.j(2), .s("yes"));
    fun(.s("yes"));
    fun(.j(2));
    fun(.s("yes"), .j(3));
    fun(4, .s("yes"));
  end
endmodule
