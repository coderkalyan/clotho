// In a sampled expression a const cast, an automatic variable and a variable read in
// the body of a function have their current value, beside the sampled value of v.
module top;
  int v = 1;
  int g = 1;

  function automatic int add_g(input int value);
    return value + g;
  endfunction

  initial begin
    automatic int a = 1;
    #10 v = 2;
    g = 2;
    a = 2;
    $display("const cast: sampled=%0d", $sampled(10 * v + const'(v)));
    $display("automatic: sampled=%0d", $sampled(10 * v + a));
    $display("function body: sampled=%0d", $sampled(add_g(10 * v)));
  end
endmodule
