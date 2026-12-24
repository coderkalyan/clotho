module top;
  function void fun(int j, string s = "no");
    $display("%0d %s", j, s);
  endfunction
  initial begin
    fun(.s(), .j());
  end
endmodule
