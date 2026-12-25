// 35.5.6, 35.7: string is permitted as an output argument.
module t;
  import "DPI-C" function void imp_name(output string s);
  export "DPI-C" function exp_name;
  function void exp_name(output string s); s = "done"; endfunction
  string s;
  initial begin
    exp_name(s);
    $display("s=%s", s);
  end
endmodule
