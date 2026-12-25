// 35.5.5, 35.5.6: chandle is permitted as a result and as an argument.
module t;
  import "DPI-C" function chandle imp_open(input chandle parent, output chandle child);
  export "DPI-C" function exp_pass;
  function chandle exp_pass(input chandle a, output chandle b);
    b = a;
    return a;
  endfunction
  chandle r, a, b;
  initial begin
    r = exp_pass(a, b);
    $display("r null=%b b null=%b", r == null, b == null);
  end
endmodule
