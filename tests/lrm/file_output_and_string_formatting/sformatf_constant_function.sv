// $sformatf can be called in a constant function, with arguments that change while the
// function is evaluated.
module sformatf_constant_function;
  function automatic string list(int n);
    string r;
    r = "";
    for (int i = 0; i < n; i++) r = {r, $sformatf("%0d,", i)};
    return r;
  endfunction

  localparam string L = list(3);

  initial $display("%s", L);
endmodule
