module top;
  function void fun(int j = 1, string s = "no");
    $display("%0d %s", j, s);
  endfunction
  initial begin
    fun(.s("yes"), 2);
  end
endmodule
