// A set expression may not use a variable that is not an argument.
module test;
  int vals[2] = '{1, 3};
  bit [3:0] a;

  covergroup cg;
    cp: coverpoint a {
      bins b[] = vals;
    }
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
  end
endmodule
