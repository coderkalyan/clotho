// A function called in bins may not have an output argument.
module test;
  bit [3:0] a;

  function automatic int f(output int o);
    o = 1;
    return 1;
  endfunction

  covergroup cg (int n);
    cp: coverpoint a {
      bins b = {f(n)};
    }
  endgroup

  cg c;

  initial begin
    c = new(4);
    c.sample();
  end
endmodule
